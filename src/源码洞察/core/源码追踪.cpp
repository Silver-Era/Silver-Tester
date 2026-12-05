//源码追踪 —— 实现（声明见 源码追踪.h）
#include "源码追踪.h"

#include "编码.h"
#include "进程执行.h"

#include "nlohmann/json.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //文件指纹
        struct 文件指纹
        {
            //最后写入时间（文件系统原生计数）
            int64_t 修改时间 = 0;
            //文件大小
            uint64_t 大小 = 0;
        };

        //单个测试包的追踪配置
        struct 包追踪配置
        {
            //测试包
            测试包 包;
            //源码仓库根
            std::filesystem::path 仓库根;
            //是否启用追踪
            bool 启用 = false;
            //源码根（仓库相对路径）
            std::vector<std::string> 源码根;
            //套件名 → 关联源码
            std::unordered_map<std::string, std::vector<std::string>> 套件源码;
            //全部关联源码
            std::vector<std::string> 全部源码;
            //全局依赖（显式补充的构建文件等）
            std::vector<std::string> 全局依赖;
            //全局排除（路径 / 通配）
            std::vector<std::string> 全局排除;
            //套件专属排除
            std::unordered_map<std::string, std::vector<std::string>> 套件排除;
            //是否已有基线
            bool 有基线 = false;
            //基线提交
            std::string 基线头;
            //基线文件指纹
            std::map<std::string, 文件指纹> 基线文件;
            //构建/读取错误
            std::vector<std::string> 错误;
        };

        //全局状态
        std::mutex 全局锁;
        std::vector<包追踪配置> 配置集;
        std::vector<包追踪状态> 结果集;
        //最近一次扫描使用的包表（供重新扫描）
        std::vector<测试包> 最近包表;
        bool 已扫描 = false;
        std::atomic<bool> 待刷新{ false };

        //程序目录
        std::filesystem::path 程序目录获取(void)
        {
            wchar_t 缓冲[MAX_PATH] = {};
            const DWORD 长度 = ::GetModuleFileNameW(nullptr, 缓冲, MAX_PATH);
            //取不到时退回当前目录
            if (长度 == 0)
                return std::filesystem::current_path();
            return std::filesystem::path(std::wstring(缓冲, 长度)).parent_path();
        }

        //基线文件路径
        std::filesystem::path 基线文件路径(void)
        {
            //中文文件名必须用宽字符拼接，避免按系统 ANSI 解释
            return 程序目录获取() / L"out" / L"追踪基线.json";
        }

        //反斜杠转正斜杠
        std::string 正斜杠化(std::string 文本)
        {
            std::replace(文本.begin(), 文本.end(), '\\', '/');
            return 文本;
        }

        //转小写
        std::string 小写化(std::string 文本)
        {
            for (char& 字符 : 文本)
            {
                //仅处理 ASCII 大写
                if (字符 >= 'A' && 字符 <= 'Z')
                    字符 = static_cast<char>(字符 - 'A' + 'a');
            }
            return 文本;
        }

        //匹配用规范化
        std::string 规范化(const std::string& 文本)
        {
            return 小写化(正斜杠化(文本));
        }

        //去掉首尾空白
        std::string 去空白(const std::string& 文本)
        {
            const std::size_t 起点 = 文本.find_first_not_of(" \t\r\n");
            //全空白
            if (起点 == std::string::npos)
                return std::string();
            const std::size_t 终点 = 文本.find_last_not_of(" \t\r\n");
            return 文本.substr(起点, 终点 - 起点 + 1);
        }

        //绝对路径转仓库相对路径
        std::string 仓库相对路径(const std::filesystem::path& 绝对, const std::filesystem::path& 根)
        {
            std::error_code 错误码;
            const std::filesystem::path 相对 = std::filesystem::relative(绝对, 根, 错误码);
            //计算失败或位于仓库外
            if (错误码 || 相对.empty())
                return std::string();
            const std::string 文本 = 正斜杠化(编码_路径到utf8(相对));
            //仍在上级目录说明不在仓库内
            if (文本.rfind("../", 0) == 0 || 文本 == "..")
                return std::string();
            return 文本;
        }

        //读取整份文本文件（去 UTF-8 BOM）
        bool 文本读取(const std::filesystem::path& 路径, std::string& 输出)
        {
            std::ifstream 输入(路径, std::ios::binary);
            //文件无法打开
            if (!输入)
                return false;
            std::ostringstream 缓冲;
            缓冲 << 输入.rdbuf();
            输出 = 缓冲.str();
            //去掉 UTF-8 BOM
            if (输出.size() >= 3 &&
                static_cast<unsigned char>(输出[0]) == 0xEF &&
                static_cast<unsigned char>(输出[1]) == 0xBB &&
                static_cast<unsigned char>(输出[2]) == 0xBF)
                输出.erase(0, 3);
            return true;
        }

        //解析 include 行
        void include解析(const std::string& 文本, std::vector<std::string>& 输出)
        {
            std::size_t 位置 = 0;
            //逐个查找 #include
            while ((位置 = 文本.find("#include", 位置)) != std::string::npos)
            {
                std::size_t 行尾 = 文本.find('\n', 位置);
                //末行没有换行
                if (行尾 == std::string::npos)
                    行尾 = 文本.size();
                const std::string 行 = 文本.substr(位置, 行尾 - 位置);
                const std::size_t 引号一 = 行.find('"');
                //只看双引号包含
                if (引号一 != std::string::npos)
                {
                    const std::size_t 引号二 = 行.find('"', 引号一 + 1);
                    if (引号二 != std::string::npos)
                        输出.push_back(行.substr(引号一 + 1, 引号二 - 引号一 - 1));
                }
                位置 += 8;
            }
        }

        //是否标识符字符
        bool 标识符字符(char 字符)
        {
            return (字符 >= 'A' && 字符 <= 'Z') ||
                (字符 >= 'a' && 字符 <= 'z') ||
                (字符 >= '0' && 字符 <= '9') ||
                字符 == '_';
        }

        //解析 gtest 套件名（手写扫描，避免正则在大文件上的开销）
        void 套件解析(const std::string& 文本, std::vector<std::string>& 输出)
        {
            //覆盖常见 TEST 宏形式
            static const char* 宏表[] =
            {
                "TEST(", "TEST_F(", "TEST_P(", "TYPED_TEST(", "TYPED_TEST_P(",
                "TEST_FIXTURE("
            };

            for (const char* 宏 : 宏表)
            {
                const std::string 宏文本 = 宏;
                std::size_t 位置 = 0;
                //逐个查找宏
                while ((位置 = 文本.find(宏文本, 位置)) != std::string::npos)
                {
                    //宏前必须是边界，避免命中 MYTEST(
                    if (位置 > 0 && 标识符字符(文本[位置 - 1]))
                    {
                        位置 += 宏文本.size();
                        continue;
                    }

                    std::size_t 起点 = 位置 + 宏文本.size();
                    //跳过空白
                    while (起点 < 文本.size() &&
                        (文本[起点] == ' ' || 文本[起点] == '\t' || 文本[起点] == '\r' || 文本[起点] == '\n'))
                    {
                        ++起点;
                    }
                    std::size_t 终点 = 起点;
                    //取标识符
                    while (终点 < 文本.size() && 标识符字符(文本[终点]))
                        ++终点;
                    if (终点 > 起点)
                        输出.push_back(文本.substr(起点, 终点 - 起点));
                    位置 += 宏文本.size();
                }
            }
        }

        //寻找 git.exe
        const std::filesystem::path& git路径(void)
        {
            static const std::filesystem::path 路径 = []()
            {
                wchar_t 缓冲[MAX_PATH] = {};
                const DWORD 长度 = ::SearchPathW(nullptr, L"git.exe", nullptr,
                    MAX_PATH, 缓冲, nullptr);
                //系统 PATH 命中
                if (长度 > 0 && 长度 < MAX_PATH)
                    return std::filesystem::path(std::wstring(缓冲, 长度));
                //常见安装目录兜底
                const wchar_t* 候选[] =
                {
                    L"C:\\Program Files\\Git\\cmd\\git.exe",
                    L"C:\\Program Files\\Git\\bin\\git.exe",
                    L"C:\\Program Files (x86)\\Git\\cmd\\git.exe"
                };
                for (const wchar_t* 项 : 候选)
                {
                    //文件存在即采用
                    if (::GetFileAttributesW(项) != INVALID_FILE_ATTRIBUTES)
                        return std::filesystem::path(项);
                }
                return std::filesystem::path();
            }();
            return 路径;
        }

        //执行 git 命令
        bool git执行(const std::filesystem::path& 仓库根, const std::vector<std::string>& 参数,
            std::string& 标准输出, std::string& 错误)
        {
            const std::filesystem::path git = git路径();
            //没有 git 直接失败
            if (git.empty())
            {
                错误 = "未找到 git.exe";
                return false;
            }
            执行结果 执行;
            std::string 启动错误;
            //Git 只读查询，超时给 30 秒
            if (!进程_执行(git, 参数, 仓库根, 30000, 执行, 启动错误))
            {
                错误 = 启动错误;
                return false;
            }
            标准输出 = 执行.标准输出;
            //非零退出码视为失败
            if (执行.退出码 != 0)
            {
                错误 = 执行.标准错误.empty()
                    ? ("git 退出码 " + std::to_string(执行.退出码))
                    : 执行.标准错误;
                return false;
            }
            return true;
        }

        //由目录向上求仓库根
        std::filesystem::path git根(const std::filesystem::path& 目录)
        {
            std::string 输出;
            std::string 错误;
            if (!git执行(目录, { "rev-parse", "--show-toplevel" }, 输出, 错误))
                return std::filesystem::path();
            const std::string 文本 = 去空白(输出);
            //无输出视为失败
            if (文本.empty())
                return std::filesystem::path();
            return 编码_utf8到路径(文本);
        }

        //取当前 HEAD
        std::string git头(const std::filesystem::path& 仓库根)
        {
            std::string 输出;
            std::string 错误;
            if (!git执行(仓库根, { "rev-parse", "HEAD" }, 输出, 错误))
                return std::string();
            return 去空白(输出);
        }

        //取两次提交之间的变更文件
        void git变更(const std::filesystem::path& 仓库根, const std::string& 基线,
            std::vector<std::string>& 输出)
        {
            输出.clear();
            std::string 标准输出;
            std::string 错误;
            //-z 以 NUL 分隔，避免中文路径被转义
            if (!git执行(仓库根, { "diff", "--name-only", "-z", 基线, "HEAD" },
                标准输出, 错误))
                return;

            std::size_t 起点 = 0;
            while (起点 < 标准输出.size())
            {
                std::size_t 终点 = 标准输出.find('\0', 起点);
                //末项没有结尾 NUL
                if (终点 == std::string::npos)
                    终点 = 标准输出.size();
                std::string 路径 = 标准输出.substr(起点, 终点 - 起点);
                起点 = 终点 + 1;
                if (路径.empty())
                    continue;
                输出.push_back(正斜杠化(std::move(路径)));
            }
        }

        //取文件指纹
        bool 指纹获取(const std::filesystem::path& 路径, 文件指纹& 输出)
        {
            std::error_code 错误码;
            const std::filesystem::file_time_type 时间 =
                std::filesystem::last_write_time(路径, 错误码);
            //读取失败
            if (错误码)
                return false;
            const uintmax_t 大小 = std::filesystem::file_size(路径, 错误码);
            //读取失败
            if (错误码)
                return false;
            输出.修改时间 = static_cast<int64_t>(时间.time_since_epoch().count());
            输出.大小 = static_cast<uint64_t>(大小);
            return true;
        }

        //收集目录下全部文件
        void 目录收集(const std::filesystem::path& 绝对根, const std::filesystem::path& 仓库根,
            std::map<std::string, 文件指纹>& 输出)
        {
            std::error_code 错误码;
            std::filesystem::recursive_directory_iterator 迭代(绝对根,
                std::filesystem::directory_options::skip_permission_denied, 错误码);
            const std::filesystem::recursive_directory_iterator 结束;
            while (迭代 != 结束)
            {
                //迭代出错即停止
                if (错误码)
                    break;
                const std::filesystem::directory_entry& 项 = *迭代;
                std::error_code 项错误码;
                //跳过 .git 与构建输出
                if (项.is_directory(项错误码))
                {
                    const std::wstring 名称 = 项.path().filename().wstring();
                    if (名称 == L".git" || 名称 == L"out" || 名称 == L"build")
                        迭代.disable_recursion_pending();
                    迭代.increment(错误码);
                    continue;
                }
                //只收普通文件
                if (项.is_regular_file(项错误码))
                {
                    const std::string 相对 = 仓库相对路径(项.path(), 仓库根);
                    if (!相对.empty())
                    {
                        文件指纹 值;
                        if (指纹获取(项.path(), 值))
                            输出[规范化(相对)] = 值;
                    }
                }
                迭代.increment(错误码);
            }
        }

        //加入源码集（按规范化路径去重）
        void 源码加入(std::vector<std::string>& 源码集, std::unordered_set<std::string>& 已知,
            const std::string& 路径)
        {
            const std::string 规范 = 规范化(路径);
            //空路径或已存在
            if (规范.empty() || !已知.insert(规范).second)
                return;
            源码集.push_back(路径);
        }

        //为头文件补充同名实现文件
        void 补充实现文件(包追踪配置& 配置, const std::string& 头文件,
            std::vector<std::string>& 源码集, std::unordered_set<std::string>& 已知)
        {
            std::filesystem::path 路径 = 编码_utf8到路径(头文件);
            const std::string 扩展 = 小写化(路径.extension().string());
            //只处理头文件
            if (扩展 != ".h" && 扩展 != ".hpp")
                return;
            路径.replace_extension(".cpp");
            std::error_code 错误码;
            //实现文件不存在则跳过
            if (!std::filesystem::is_regular_file(配置.仓库根 / 路径, 错误码))
                return;
            const std::string 相对 = 仓库相对路径(配置.仓库根 / 路径, 配置.仓库根);
            if (!相对.empty())
                源码加入(源码集, 已知, 相对);
        }

        //递归收集测试文件的依赖
        void 依赖收集(包追踪配置& 配置, const std::filesystem::path& 当前文件,
            const std::filesystem::path& 测试源码根, std::unordered_set<std::string>& 辅助已访问,
            std::vector<std::string>& 源码集, std::unordered_set<std::string>& 已收录)
        {
            std::string 文本;
            //文件读不到就结束
            if (!文本读取(当前文件, 文本))
                return;

            std::vector<std::string> include集;
            include解析(文本, include集);
            for (std::string include : include集)
            {
                include = 正斜杠化(std::move(include));
                //引擎源码：直接收编并补同名实现
                if (include.rfind("Engine/", 0) == 0)
                {
                    源码加入(源码集, 已收录, include);
                    补充实现文件(配置, include, 源码集, 已收录);
                    continue;
                }

                //测试辅助头：先按当前目录找，再按测试源码根找
                std::filesystem::path 候选一 = 当前文件.parent_path() / 编码_utf8到路径(include);
                std::filesystem::path 候选二 = 测试源码根 / 编码_utf8到路径(include);
                std::filesystem::path 命中;
                std::error_code 错误码;
                if (std::filesystem::is_regular_file(候选一, 错误码))
                    命中 = 候选一;
                else if (std::filesystem::is_regular_file(候选二, 错误码))
                    命中 = 候选二;
                //找不到就不处理
                if (命中.empty())
                    continue;

                const std::string 相对 = 仓库相对路径(命中, 配置.仓库根);
                if (相对.empty())
                    continue;
                源码加入(源码集, 已收录, 相对);
                补充实现文件(配置, 相对, 源码集, 已收录);

                //只递归测试源码目录内的辅助头
                const std::filesystem::path 辅助相对 =
                    std::filesystem::relative(命中, 测试源码根, 错误码);
                if (错误码 || 辅助相对.empty())
                    continue;
                const std::wstring 辅助文本 = 辅助相对.wstring();
                //以 .. 开头说明在测试源码目录之外
                if (辅助文本.rfind(L"..", 0) == 0)
                    continue;
                //避免循环引用
                if (!辅助已访问.insert(规范化(相对)).second)
                    continue;
                依赖收集(配置, 命中, 测试源码根, 辅助已访问, 源码集, 已收录);
            }
        }

        //合并一个套件的关联源码
        void 合并套件源码(包追踪配置& 配置, const std::string& 套件,
            const std::vector<std::string>& 源码集)
        {
            //空源码集不记录
            if (源码集.empty())
                return;
            std::vector<std::string>& 目标 = 配置.套件源码[套件];
            std::unordered_set<std::string> 已知;
            for (const std::string& 项 : 目标)
                已知.insert(规范化(项));
            for (const std::string& 项 : 源码集)
            {
                if (已知.insert(规范化(项)).second)
                    目标.push_back(项);
            }
        }

        //读取基线
        void 基线读取(包追踪配置& 配置, const nlohmann::json& 根)
        {
            配置.有基线 = false;
            配置.基线头.clear();
            配置.基线文件.clear();

            const auto 包集 = 根.find("packages");
            //没有 packages 节点
            if (包集 == 根.end() || !包集->is_object())
                return;
            const auto 包项 = 包集->find(配置.包.标识);
            //当前包没有基线
            if (包项 == 包集->end() || !包项->is_object())
                return;

            配置.有基线 = true;
            const auto 头 = 包项->find("head");
            if (头 != 包项->end() && 头->is_string())
                配置.基线头 = 头->get<std::string>();

            const auto 文件集 = 包项->find("files");
            if (文件集 == 包项->end() || !文件集->is_object())
                return;
            for (auto 迭代 = 文件集->begin(); 迭代 != 文件集->end(); ++迭代)
            {
                //只收对象值
                if (!迭代.value().is_object())
                    continue;
                文件指纹 值;
                const auto 时间 = 迭代.value().find("mtime");
                const auto 大小 = 迭代.value().find("size");
                if (时间 != 迭代.value().end() && 时间->is_number_integer())
                    值.修改时间 = 时间->get<int64_t>();
                if (大小 != 迭代.value().end() && 大小->is_number_integer())
                    值.大小 = 大小->get<uint64_t>();
                配置.基线文件[规范化(迭代.key())] = 值;
            }
        }

        //把一组源码加入指定套件
        void 套件源码加入(包追踪配置& 配置, const std::vector<std::string>& 套件集,
            const std::vector<std::string>& 源码集)
        {
            for (const std::string& 套件 : 套件集)
                合并套件源码(配置, 套件, 源码集);
        }

        //把一组排除模式加入指定套件
        void 套件排除加入(包追踪配置& 配置, const std::vector<std::string>& 套件集,
            const std::vector<std::string>& 排除集)
        {
            //没有排除项直接结束
            if (排除集.empty())
                return;
            for (const std::string& 套件 : 套件集)
            {
                std::vector<std::string>& 目标 = 配置.套件排除[套件];
                std::unordered_set<std::string> 已知;
                for (const std::string& 项 : 目标)
                    已知.insert(规范化(项));
                for (const std::string& 项 : 排除集)
                {
                    if (已知.insert(规范化(项)).second)
                        目标.push_back(项);
                }
            }
        }

        //应用追踪覆写清单
        void 覆写应用(包追踪配置& 配置)
        {
            //显式配置优先，否则自动寻找 packages/<id>.track.json
            std::filesystem::path 清单路径 = 配置.包.追踪清单;
            if (清单路径.empty())
                清单路径 = 配置.包.清单路径.parent_path()
                    / 编码_utf8到路径(配置.包.标识 + ".track.json");

            std::error_code 错误码;
            //没有覆写清单就结束
            if (!std::filesystem::is_regular_file(清单路径, 错误码))
                return;

            std::string 文本;
            if (!文本读取(清单路径, 文本))
            {
                配置.错误.push_back("无法读取追踪清单：" + 编码_路径到utf8(清单路径));
                return;
            }

            nlohmann::json 根;
            try
            {
                根 = nlohmann::json::parse(文本);
            }
            catch (const std::exception& 异常)
            {
                配置.错误.push_back("追踪清单解析失败：" + 编码_路径到utf8(清单路径)
                    + "：" + 异常.what());
                return;
            }

            //全局附加依赖
            const auto 全局字段 = 根.find("global_sources");
            if (全局字段 != 根.end() && 全局字段->is_array())
            {
                for (const auto& 项 : *全局字段)
                {
                    //只收字符串
                    if (!项.is_string())
                        continue;
                    const std::string 相对 = 正斜杠化(项.get<std::string>());
                    if (!相对.empty())
                        配置.全局依赖.push_back(相对);
                }
            }

            //全局黑名单
            const auto 全局排除字段 = 根.find("global_exclude");
            if (全局排除字段 != 根.end() && 全局排除字段->is_array())
            {
                for (const auto& 项 : *全局排除字段)
                {
                    //只收字符串
                    if (!项.is_string())
                        continue;
                    const std::string 模式 = 正斜杠化(项.get<std::string>());
                    if (!模式.empty())
                        配置.全局排除.push_back(模式);
                }
            }

            //逐条覆写
            const auto 条目字段 = 根.find("entries");
            if (条目字段 == 根.end() || !条目字段->is_array())
                return;
            for (const auto& 条目 : *条目字段)
            {
                //条目必须是对象
                if (!条目.is_object())
                    continue;

                //源码列表
                std::vector<std::string> 源码集;
                const auto 源码字段 = 条目.find("sources");
                if (源码字段 != 条目.end() && 源码字段->is_array())
                {
                    for (const auto& 项 : *源码字段)
                    {
                        //只收字符串
                        if (!项.is_string())
                            continue;
                        const std::string 相对 = 正斜杠化(项.get<std::string>());
                        if (!相对.empty())
                            源码集.push_back(相对);
                    }
                }
                //条目专属黑名单
                std::vector<std::string> 排除集;
                const auto 排除字段 = 条目.find("exclude");
                if (排除字段 != 条目.end() && 排除字段->is_array())
                {
                    for (const auto& 项 : *排除字段)
                    {
                        //只收字符串
                        if (!项.is_string())
                            continue;
                        const std::string 模式 = 正斜杠化(项.get<std::string>());
                        if (!模式.empty())
                            排除集.push_back(模式);
                    }
                }
                //源码与排除都为空就跳过
                if (源码集.empty() && 排除集.empty())
                    continue;

                //显式套件
                std::vector<std::string> 套件集;
                const auto 套件字段 = 条目.find("suites");
                if (套件字段 != 条目.end() && 套件字段->is_array())
                {
                    for (const auto& 项 : *套件字段)
                    {
                        //只收字符串
                        if (项.is_string())
                            套件集.push_back(项.get<std::string>());
                    }
                }

                //未显式给套件时，从测试文件解析
                if (套件集.empty())
                {
                    const auto 文件字段 = 条目.find("test_files");
                    if (文件字段 != 条目.end() && 文件字段->is_array())
                    {
                        for (const auto& 项 : *文件字段)
                        {
                            //只收字符串
                            if (!项.is_string())
                                continue;
                            std::filesystem::path 文件 = 配置.仓库根
                                / 编码_utf8到路径(项.get<std::string>());
                            std::string 文件文本;
                            if (!文本读取(文件, 文件文本))
                                continue;
                            套件解析(文件文本, 套件集);
                        }
                    }
                }

                //有套件就挂到套件上，否则作为全局配置
                if (!套件集.empty())
                {
                    套件源码加入(配置, 套件集, 源码集);
                    套件排除加入(配置, 套件集, 排除集);
                }
                else
                {
                    for (const std::string& 项 : 源码集)
                        配置.全局依赖.push_back(项);
                    for (const std::string& 项 : 排除集)
                        配置.全局排除.push_back(项);
                }
            }
        }

        //构建依赖映射
        void 映射构建(包追踪配置& 配置)
        {
            //启用状态下重建错误列表
            if (配置.启用)
                配置.错误.clear();

            配置.套件源码.clear();
            配置.全部源码.clear();
            配置.全局依赖.clear();
            配置.全局排除.clear();
            配置.套件排除.clear();

            //未启用直接结束
            if (!配置.启用)
                return;

            const std::filesystem::path 测试根 = 配置.包.测试源码目录;
            std::error_code 错误码;
            //逐测试文件解析套件与依赖
            if (!测试根.empty() && std::filesystem::is_directory(测试根, 错误码))
            {
                std::filesystem::recursive_directory_iterator 迭代(测试根,
                    std::filesystem::directory_options::skip_permission_denied, 错误码);
                const std::filesystem::recursive_directory_iterator 结束;
                while (迭代 != 结束)
                {
                    //迭代出错即停止
                    if (错误码)
                        break;
                    const std::filesystem::directory_entry& 项 = *迭代;
                    std::error_code 项错误码;
                    //只处理 .cpp 测试源码
                    if (项.is_regular_file(项错误码) && 项.path().extension() == L".cpp")
                    {
                        std::string 文本;
                        if (文本读取(项.path(), 文本))
                        {
                            std::vector<std::string> 套件集;
                            套件解析(文本, 套件集);
                            //没有套件的文件（辅助/注册锚）跳过
                            if (!套件集.empty())
                            {
                                std::unordered_set<std::string> 辅助已访问;
                                std::unordered_set<std::string> 已收录;
                                std::vector<std::string> 源码集;
                                const std::string 测试相对 =
                                    仓库相对路径(项.path(), 配置.仓库根);
                                //测试文件自身纳入追踪
                                if (!测试相对.empty())
                                    源码加入(源码集, 已收录, 测试相对);
                                依赖收集(配置, 项.path(), 测试根, 辅助已访问,
                                    源码集, 已收录);
                                套件源码加入(配置, 套件集, 源码集);
                            }
                        }
                    }
                    迭代.increment(错误码);
                }
            }

            //覆写清单（显式依赖 / 黑名单只从这里配置）
            覆写应用(配置);

            //汇总全部源码并去重
            std::unordered_set<std::string> 已知;
            for (const auto& [套件, 源码集] : 配置.套件源码)
            {
                for (const std::string& 项 : 源码集)
                {
                    if (已知.insert(规范化(项)).second)
                        配置.全部源码.push_back(项);
                }
            }
            for (const std::string& 项 : 配置.全局依赖)
            {
                if (已知.insert(规范化(项)).second)
                    配置.全部源码.push_back(项);
            }
        }

        //源路径是否命中变更路径
        bool 路径命中(const std::string& 源, const std::string& 变更)
        {
            const std::string 规范源 = 规范化(源);
            const std::string 规范变更 = 规范化(变更);
            //空路径不命中
            if (规范源.empty())
                return false;
            //目录前缀
            if (规范源.back() == '/')
                return 规范变更.rfind(规范源, 0) == 0;
            //通配符
            if (规范源.find('*') != std::string::npos ||
                规范源.find('?') != std::string::npos)
            {
                std::string 正则文本 = "^";
                for (std::size_t 下标 = 0; 下标 < 规范源.size(); ++下标)
                {
                    const char 字符 = 规范源[下标];
                    //星号：** 跨目录，* 单段
                    if (字符 == '*')
                    {
                        if (下标 + 1 < 规范源.size() && 规范源[下标 + 1] == '*')
                        {
                            正则文本 += ".*";
                            ++下标;
                        }
                        else
                            正则文本 += "[^/]*";
                    }
                    //问号：单字符
                    else if (字符 == '?')
                        正则文本 += ".";
                    //正则元字符转义
                    else if (字符 == '.' || 字符 == '+' || 字符 == '(' || 字符 == ')' ||
                        字符 == '[' || 字符 == ']' || 字符 == '{' || 字符 == '}' ||
                        字符 == '^' || 字符 == '$' || 字符 == '|' || 字符 == '\\')
                    {
                        正则文本 += '\\';
                        正则文本 += 字符;
                    }
                    else
                        正则文本 += 字符;
                }
                正则文本 += "$";
                try
                {
                    return std::regex_match(规范变更, std::regex(正则文本));
                }
                catch (const std::exception&)
                {
                    return false;
                }
            }
            //精确匹配
            return 规范源 == 规范变更;
        }

        //路径是否命中任一排除模式
        bool 路径被排除(const std::vector<std::string>& 模式集, const std::string& 路径)
        {
            for (const std::string& 模式 : 模式集)
            {
                if (路径命中(模式, 路径))
                    return true;
            }
            return false;
        }

        //收集当前文件指纹
        void 当前文件收集(包追踪配置& 配置, std::map<std::string, 文件指纹>& 输出)
        {
            输出.clear();
            //逐个关联源码取指纹
            for (const std::string& 相对 : 配置.全部源码)
            {
                const std::filesystem::path 绝对 = 配置.仓库根 / 编码_utf8到路径(相对);
                文件指纹 值;
                if (指纹获取(绝对, 值))
                    输出[规范化(相对)] = 值;
            }

            //源码根：目录递归，单文件直接取
            for (const std::string& 根 : 配置.源码根)
            {
                const std::filesystem::path 绝对根 = 配置.仓库根 / 编码_utf8到路径(根);
                std::error_code 错误码;
                if (std::filesystem::is_directory(绝对根, 错误码))
                {
                    目录收集(绝对根, 配置.仓库根, 输出);
                    continue;
                }
                if (!std::filesystem::is_regular_file(绝对根, 错误码))
                    continue;
                文件指纹 值;
                if (指纹获取(绝对根, 值))
                    输出[规范化(根)] = 值;
            }
        }

        //扫描单个包
        包追踪状态 单包扫描(包追踪配置& 配置)
        {
            包追踪状态 结果;
            结果.包标识 = 配置.包.标识;
            结果.已启用 = 配置.启用;

            //未启用直接返回
            if (!配置.启用)
            {
                结果.错误 = 配置.错误;
                return 结果;
            }

            //构建映射
            映射构建(配置);
            结果.错误 = 配置.错误;
            结果.套件排除 = 配置.套件排除;

            //当前文件指纹
            std::map<std::string, 文件指纹> 当前;
            当前文件收集(配置, 当前);

            //变更集合：规范化路径 → 显示路径
            std::map<std::string, std::string> 变更;

            //git 提交间变更
            if (配置.有基线 && !配置.基线头.empty())
            {
                std::vector<std::string> 提交变更;
                git变更(配置.仓库根, 配置.基线头, 提交变更);
                for (const std::string& 路径 : 提交变更)
                {
                    const std::string 规范 = 规范化(路径);
                    if (!规范.empty())
                        变更[规范] = 路径;
                }
            }

            //文件指纹变更
            if (配置.有基线)
            {
                for (const auto& [规范, 指纹] : 当前)
                {
                    const auto 旧项 = 配置.基线文件.find(规范);
                    //新增或指纹变化
                    if (旧项 == 配置.基线文件.end() ||
                        旧项->second.修改时间 != 指纹.修改时间 ||
                        旧项->second.大小 != 指纹.大小)
                    {
                        if (变更.find(规范) == 变更.end())
                            变更[规范] = 规范;
                    }
                }
                //基线里有、当前没有 → 删除
                for (const auto& [规范, 指纹] : 配置.基线文件)
                {
                    if (当前.find(规范) == 当前.end())
                        变更.emplace(规范, 规范);
                }
            }
            else
                结果.基线缺失 = true;

            //先应用全局黑名单
            std::map<std::string, std::string> 有效变更;
            for (const auto& [规范, 显示] : 变更)
            {
                if (!路径被排除(配置.全局排除, 显示))
                    有效变更[规范] = 显示;
            }

            //全局依赖变更
            std::set<std::string> 全局变更;
            for (const std::string& 依赖 : 配置.全局依赖)
            {
                for (const auto& [规范, 显示] : 有效变更)
                {
                    //任一命中即停止
                    if (路径命中(依赖, 显示))
                    {
                        全局变更.insert(显示);
                        break;
                    }
                }
            }

            //逐套件匹配
            for (const auto& [套件, 源码集] : 配置.套件源码)
            {
                //套件专属黑名单
                const auto 排除项 = 配置.套件排除.find(套件);
                static const std::vector<std::string> 空排除;
                const std::vector<std::string>& 本套件排除 =
                    排除项 != 配置.套件排除.end() ? 排除项->second : 空排除;

                std::set<std::string> 命中;
                for (const auto& [规范, 显示] : 有效变更)
                {
                    //命中套件黑名单则跳过
                    if (路径被排除(本套件排除, 显示))
                        continue;
                    for (const std::string& 源 : 源码集)
                    {
                        //命中任一关联源码即停止
                        if (路径命中(源, 显示))
                        {
                            命中.insert(显示);
                            break;
                        }
                    }
                }
                for (const std::string& 显示 : 全局变更)
                {
                    //全局依赖也受套件黑名单约束
                    if (!路径被排除(本套件排除, 显示))
                        命中.insert(显示);
                }
                //没有命中不记录
                if (命中.empty())
                    continue;

                套件追踪状态 状态;
                状态.可能失效 = true;
                for (const std::string& 显示 : 命中)
                {
                    //展示上限 8 条
                    if (状态.变更文件.size() >= 8)
                        break;
                    状态.变更文件.push_back(显示);
                }
                结果.套件表[套件] = std::move(状态);
            }

            //包级兜底（未被逐套件映射覆盖的用例）
            std::set<std::string> 包级命中;
            for (const auto& [规范, 显示] : 有效变更)
            {
                for (const std::string& 根 : 配置.源码根)
                {
                    //命中源码根即停止
                    if (路径命中(根, 显示))
                    {
                        包级命中.insert(显示);
                        break;
                    }
                }
            }
            for (const std::string& 显示 : 全局变更)
                包级命中.insert(显示);

            if (!包级命中.empty())
            {
                结果.包级失效 = true;
                for (const std::string& 显示 : 包级命中)
                {
                    //展示上限 12 条
                    if (结果.包级变更.size() >= 12)
                        break;
                    结果.包级变更.push_back(显示);
                }
            }
            return 结果;
        }

        //写出基线
        bool 基线写入(const nlohmann::json& 根, std::string& 错误)
        {
            const std::filesystem::path 路径 = 基线文件路径();
            std::error_code 错误码;
            std::filesystem::create_directories(路径.parent_path(), 错误码);

            std::filesystem::path 临时 = 路径;
            临时 += L".tmp";
            std::ofstream 输出(临时, std::ios::binary | std::ios::trunc);
            //无法写入
            if (!输出)
            {
                错误 = "无法写入追踪基线：" + 编码_路径到utf8(临时);
                return false;
            }
            输出 << 根.dump(2);
            输出.close();

            //替换旧基线
            if (!::MoveFileExW(临时.wstring().c_str(), 路径.wstring().c_str(),
                MOVEFILE_REPLACE_EXISTING))
            {
                ::DeleteFileW(临时.wstring().c_str());
                错误 = "替换追踪基线失败：" + 编码_路径到utf8(路径);
                return false;
            }
            return true;
        }

        //读取基线 JSON
        nlohmann::json 基线读取根(void)
        {
            std::string 文本;
            //文件不存在时返回空对象
            if (!文本读取(基线文件路径(), 文本))
                return nlohmann::json::object();
            try
            {
                return nlohmann::json::parse(文本);
            }
            catch (const std::exception&)
            {
                return nlohmann::json::object();
            }
        }

        //用现有包表构建配置集（在锁外执行重活）
        std::vector<包追踪配置> 配置集构建(const std::vector<测试包>& 包表,
            const nlohmann::json& 基线根)
        {
            std::vector<包追踪配置> 新配置;
            for (const 测试包& 包 : 包表)
            {
                包追踪配置 配置;
                配置.包 = 包;
                配置.源码根 = 包.源码根集;
                配置.启用 = !包.源码根集.empty() || !包.测试源码目录.empty();
                //没有追踪配置的包跳过
                if (!配置.启用)
                    continue;

                //优先显式仓库，否则由工作目录推导
                if (!包.源码仓库.empty() &&
                    std::filesystem::is_directory(包.源码仓库))
                {
                    配置.仓库根 = 包.源码仓库;
                }
                else
                {
                    std::error_code 错误码;
                    if (std::filesystem::is_directory(包.工作目录, 错误码))
                        配置.仓库根 = git根(包.工作目录);
                }
                if (配置.仓库根.empty())
                {
                    配置.错误.push_back("无法确定源码仓库根："
                        + 编码_路径到utf8(包.工作目录));
                    配置.启用 = false;
                }

                基线读取(配置, 基线根);
                新配置.push_back(std::move(配置));
            }
            return 新配置;
        }

        //扫描一组配置（在锁外执行重活）
        std::vector<包追踪状态> 配置集扫描(std::vector<包追踪配置>& 新配置)
        {
            std::vector<包追踪状态> 新结果;
            for (包追踪配置& 配置 : 新配置)
                新结果.push_back(单包扫描(配置));
            return 新结果;
        }

        //后台扫描器：单线程串行执行异步扫描请求
        class 后台扫描器
        {
        public:
            //取单例
            static 后台扫描器& 实例(void)
            {
                static 后台扫描器 对象;
                return 对象;
            }

            //提交扫描请求
            void 请求(std::vector<测试包> 包表)
            {
                std::lock_guard<std::mutex> 锁(任务锁);
                待扫描 = std::move(包表);
                有任务 = true;
                扫描中 = true;
                条件.notify_one();
            }

            //是否正在扫描
            bool 正在扫描(void) const
            {
                return 扫描中.load();
            }

        private:
            //构造即启动后台线程
            后台扫描器(void)
            {
                线程 = std::thread([this]() { 循环(); });
            }

            //析构：通知退出并等待线程收尾
            ~后台扫描器(void)
            {
                {
                    std::lock_guard<std::mutex> 锁(任务锁);
                    退出 = true;
                }
                条件.notify_all();
                if (线程.joinable())
                    线程.join();
            }

            //后台循环
            void 循环(void)
            {
                for (;;)
                {
                    std::vector<测试包> 包表;
                    {
                        std::unique_lock<std::mutex> 锁(任务锁);
                        条件.wait(锁, [this]() { return 有任务 || 退出; });
                        //退出前不再处理新任务
                        if (退出)
                            return;
                        包表 = 待扫描;
                        有任务 = false;
                    }

                    //执行同步扫描（内部只在收尾时短暂持锁）
                    源码追踪_扫描(包表);

                    //若又来了新请求，保持“扫描中”
                    std::lock_guard<std::mutex> 锁(任务锁);
                    扫描中 = 有任务;
                }
            }

            //任务队列
            mutable std::mutex 任务锁;
            std::condition_variable 条件;
            std::vector<测试包> 待扫描;
            bool 有任务 = false;
            bool 退出 = false;
            std::thread 线程;
            std::atomic<bool> 扫描中{ false };
        };
    }

    //扫描全部测试包并刷新结果（同步）
    void 源码追踪_扫描(const std::vector<测试包>& 包表)
    {
        //锁外完成文件扫描与 git 查询
        const nlohmann::json 基线根 = 基线读取根();
        std::vector<包追踪配置> 新配置 = 配置集构建(包表, 基线根);
        std::vector<包追踪状态> 新结果 = 配置集扫描(新配置);

        //收尾时短暂持锁替换结果
        {
            std::lock_guard<std::mutex> 锁(全局锁);
            配置集 = std::move(新配置);
            结果集 = std::move(新结果);
            最近包表 = 包表;
            已扫描 = true;
            待刷新 = false;
        }
    }

    //用上次扫描的包表重新扫描（同步）
    void 源码追踪_重新扫描(void)
    {
        std::vector<测试包> 包表;
        {
            std::lock_guard<std::mutex> 锁(全局锁);
            //未扫描过就不处理
            if (!已扫描)
                return;
            包表 = 最近包表;
        }
        源码追踪_扫描(包表);
    }

    //异步扫描
    void 源码追踪_扫描_异步(const std::vector<测试包>& 包表)
    {
        后台扫描器::实例().请求(包表);
    }

    //异步重扫
    void 源码追踪_重新扫描_异步(void)
    {
        std::vector<测试包> 包表;
        {
            std::lock_guard<std::mutex> 锁(全局锁);
            //未扫描过就不处理
            if (!已扫描)
                return;
            包表 = 最近包表;
        }
        后台扫描器::实例().请求(std::move(包表));
    }

    //是否正在后台扫描
    bool 源码追踪_是否扫描中(void)
    {
        return 后台扫描器::实例().正在扫描();
    }

    //是否启用了任一包的追踪
    bool 源码追踪_已启用(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        for (const 包追踪状态& 结果 : 结果集)
        {
            if (结果.已启用)
                return true;
        }
        return false;
    }

    //可能失效的套件总数
    std::size_t 源码追踪_失效套件数(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        std::size_t 计数 = 0;
        for (const 包追踪状态& 结果 : 结果集)
        {
            for (const auto& [套件, 状态] : 结果.套件表)
            {
                if (状态.可能失效)
                    ++计数;
            }
        }
        return 计数;
    }

    //包级兜底失效的测试包数量
    std::size_t 源码追踪_失效包数(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        std::size_t 计数 = 0;
        for (const 包追踪状态& 结果 : 结果集)
        {
            if (结果.包级失效)
                ++计数;
        }
        return 计数;
    }

    //尚无基线的测试包数量
    std::size_t 源码追踪_基线缺失包数(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        std::size_t 计数 = 0;
        for (const 包追踪状态& 结果 : 结果集)
        {
            if (结果.已启用 && 结果.基线缺失)
                ++计数;
        }
        return 计数;
    }

    //指定包是否缺少基线
    bool 源码追踪_包基线缺失(const std::string& 包标识)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        for (const 包追踪状态& 结果 : 结果集)
        {
            if (结果.包标识 == 包标识)
                return 结果.已启用 && 结果.基线缺失;
        }
        return false;
    }

    //缺少基线的包标识列表
    std::vector<std::string> 源码追踪_基线缺失包列表(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        std::vector<std::string> 列表;
        for (const 包追踪状态& 结果 : 结果集)
        {
            if (结果.已启用 && 结果.基线缺失)
                列表.push_back(结果.包标识);
        }
        return 列表;
    }

    //全部包的追踪状态快照
    std::vector<包追踪状态> 源码追踪_包状态快照(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        return 结果集;
    }

    //查询套件状态
    bool 源码追踪_套件状态查询(const std::string& 包标识, const std::string& 套件,
        std::vector<std::string>* 变更文件)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        for (const 包追踪状态& 结果 : 结果集)
        {
            //按包过滤
            if (结果.包标识 != 包标识)
                continue;

            auto 迭代 = 结果.套件表.find(套件);
            //参数化套件带 /0 后缀时退回基础名
            if (迭代 == 结果.套件表.end())
            {
                const std::size_t 斜杠 = 套件.find('/');
                if (斜杠 != std::string::npos)
                    迭代 = 结果.套件表.find(套件.substr(0, 斜杠));
            }

            //命中逐套件映射
            if (迭代 != 结果.套件表.end())
            {
                if (!迭代->second.可能失效)
                    return false;
                if (变更文件 != nullptr)
                    *变更文件 = 迭代->second.变更文件;
                return true;
            }

            //未映射的套件走包级兜底
            if (结果.包级失效)
            {
                //套件专属黑名单过滤
                const auto 排除项 = 结果.套件排除.find(套件);
                std::vector<std::string> 过滤;
                for (const std::string& 显示 : 结果.包级变更)
                {
                    if (排除项 != 结果.套件排除.end() &&
                        路径被排除(排除项->second, 显示))
                        continue;
                    过滤.push_back(显示);
                }
                //全部被排除则视为未命中
                if (过滤.empty())
                    return false;
                if (变更文件 != nullptr)
                    *变更文件 = std::move(过滤);
                return true;
            }
            return false;
        }
        return false;
    }

    //运行成功后更新基线
    void 源码追踪_基线更新(const std::vector<std::string>& 成功包标识)
    {
        //没有成功包直接结束
        if (成功包标识.empty())
            return;

        //复制配置，重活放到锁外
        std::vector<包追踪配置> 本地配置;
        {
            std::lock_guard<std::mutex> 锁(全局锁);
            //未扫描过就不处理
            if (!已扫描)
                return;
            本地配置 = 配置集;
        }

        //基线文件读写串行化
        static std::mutex 基线写锁;
        std::lock_guard<std::mutex> 写锁(基线写锁);

        nlohmann::json 根 = 基线读取根();
        if (!根.is_object())
            根 = nlohmann::json::object();
        根["version"] = 1;
        if (根.find("packages") == 根.end() || !根["packages"].is_object())
            根["packages"] = nlohmann::json::object();

        bool 有改动 = false;
        for (const std::string& 标识 : 成功包标识)
        {
            for (包追踪配置& 配置 : 本地配置)
            {
                //只处理本次成功的包
                if (配置.包.标识 != 标识 || !配置.启用)
                    continue;

                //测试文件可能在本次运行期间被修改，重新构建映射
                映射构建(配置);
                std::map<std::string, 文件指纹> 当前;
                当前文件收集(配置, 当前);

                nlohmann::json 包项 = nlohmann::json::object();
                包项["head"] = git头(配置.仓库根);
                包项["files"] = nlohmann::json::object();
                for (const auto& [规范, 指纹] : 当前)
                {
                    nlohmann::json 值 = nlohmann::json::object();
                    值["mtime"] = 指纹.修改时间;
                    值["size"] = 指纹.大小;
                    包项["files"][规范] = std::move(值);
                }
                根["packages"][标识] = std::move(包项);
                有改动 = true;
                break;
            }
        }

        //没有成功包可写
        if (!有改动)
            return;

        std::string 错误;
        if (基线写入(根, 错误))
            待刷新 = true;
    }

    //消费「基线已更新，需要刷新」标志
    bool 源码追踪_消费待刷新(void)
    {
        return 待刷新.exchange(false);
    }
}
