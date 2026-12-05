//用例源码索引 —— 实现（只解析用例宏的位置与行数，不分析用例依赖了哪些实现源码）
#include "用例源码索引.h"

//UTF-8 与本地路径互转
#include "编码.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include <utility>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //—— 线程共享状态 ——
        //保护条目表与最近包表
        std::mutex 全局锁;
        //当前条目表（整体替换，空表也为合法快照）
        用例源码条目表 条目表 = std::make_shared<const std::vector<用例源码条目>>();
        //最近一次扫描的包表（供重扫使用）
        std::vector<测试包> 最近包表;
        //是否至少完成过一次扫描
        bool 已扫描 = false;

        //是否测试宏
        bool 是测试宏(const std::string& 词)
        {
            return 词 == "TEST" || 词 == "TEST_F" || 词 == "TEST_P" ||
                词 == "TYPED_TEST" || 词 == "TYPED_TEST_P" || 词 == "TEST_F_P";
        }

        //是否标识符字符（非 ASCII 字节按 UTF-8 中文字符一并视为标识符）
        bool 是标识符字符(char 字符)
        {
            const unsigned char 值 = static_cast<unsigned char>(字符);
            return 值 >= 0x80 ||
                (值 >= 'a' && 值 <= 'z') || (值 >= 'A' && 值 <= 'Z') ||
                (值 >= '0' && 值 <= '9') || 值 == '_';
        }

        //跳过空白与注释（换行计数）
        bool 跳过空白与注释(const std::string& 文本, std::size_t& 位置, int& 行号)
        {
            while (位置 < 文本.size())
            {
                const char 字符 = 文本[位置];
                //换行
                if (字符 == '\n')
                {
                    ++行号;
                    ++位置;
                    continue;
                }
                //其余空白
                if (字符 == ' ' || 字符 == '\t' || 字符 == '\r')
                {
                    ++位置;
                    continue;
                }
                //行注释
                if (字符 == '/' && 位置 + 1 < 文本.size() && 文本[位置 + 1] == '/')
                {
                    位置 += 2;
                    while (位置 < 文本.size() && 文本[位置] != '\n')
                        ++位置;
                    continue;
                }
                //块注释
                if (字符 == '/' && 位置 + 1 < 文本.size() && 文本[位置 + 1] == '*')
                {
                    位置 += 2;
                    while (位置 + 1 < 文本.size() && !(文本[位置] == '*' && 文本[位置 + 1] == '/'))
                    {
                        if (文本[位置] == '\n')
                            ++行号;
                        ++位置;
                    }
                    位置 = (位置 + 1 < 文本.size()) ? 位置 + 2 : 文本.size();
                    continue;
                }
                return true;
            }
            return false;
        }

        //读取一个标识符
        bool 读取标识符(const std::string& 文本, std::size_t& 位置, std::string& 输出)
        {
            const std::size_t 起点 = 位置;
            while (位置 < 文本.size() && 是标识符字符(文本[位置]))
                ++位置;
            //一个字符都没读到
            if (位置 == 起点)
                return false;
            输出 = 文本.substr(起点, 位置 - 起点);
            return true;
        }

        //跳过字符串 / 字符字面量（含续行）
        void 跳过字面量(const std::string& 文本, std::size_t& 位置, int& 行号)
        {
            const char 引号 = 文本[位置];
            ++位置;
            while (位置 < 文本.size())
            {
                const char 字符 = 文本[位置];
                //转义：连同下一字符一起跳过
                if (字符 == '\\')
                {
                    位置 += (位置 + 1 < 文本.size()) ? 2 : 1;
                    continue;
                }
                if (字符 == '\n')
                    ++行号;
                ++位置;
                //遇到同类引号结束
                if (字符 == 引号)
                    return;
            }
        }

        //从函数体左花括号之后寻找匹配的右花括号
        bool 匹配函数体(const std::string& 文本, std::size_t& 位置, int& 行号, int& 结束行)
        {
            int 深度 = 1;
            while (位置 < 文本.size())
            {
                const char 字符 = 文本[位置];
                //换行
                if (字符 == '\n')
                {
                    ++行号;
                    ++位置;
                    continue;
                }
                //行注释
                if (字符 == '/' && 位置 + 1 < 文本.size() && 文本[位置 + 1] == '/')
                {
                    位置 += 2;
                    while (位置 < 文本.size() && 文本[位置] != '\n')
                        ++位置;
                    continue;
                }
                //块注释
                if (字符 == '/' && 位置 + 1 < 文本.size() && 文本[位置 + 1] == '*')
                {
                    位置 += 2;
                    while (位置 + 1 < 文本.size() && !(文本[位置] == '*' && 文本[位置 + 1] == '/'))
                    {
                        if (文本[位置] == '\n')
                            ++行号;
                        ++位置;
                    }
                    位置 = (位置 + 1 < 文本.size()) ? 位置 + 2 : 文本.size();
                    continue;
                }
                //字面量
                if (字符 == '"' || 字符 == '\'')
                {
                    跳过字面量(文本, 位置, 行号);
                    continue;
                }
                if (字符 == '{')
                    ++深度;
                else if (字符 == '}')
                {
                    --深度;
                    //深度归零即找到函数体结尾
                    if (深度 == 0)
                    {
                        结束行 = 行号;
                        ++位置;
                        return true;
                    }
                }
                ++位置;
            }
            return false;
        }

        //解析单个文件中的全部测试用例
        void 解析文件(const 用例源码条目& 模板条目, const std::string& 文本,
            std::vector<用例源码条目>& 输出)
        {
            std::size_t 位置 = 0;
            int 行号 = 1;
            while (位置 < 文本.size())
            {
                const char 字符 = 文本[位置];
                //换行
                if (字符 == '\n')
                {
                    ++行号;
                    ++位置;
                    continue;
                }
                //行注释
                if (字符 == '/' && 位置 + 1 < 文本.size() && 文本[位置 + 1] == '/')
                {
                    位置 += 2;
                    while (位置 < 文本.size() && 文本[位置] != '\n')
                        ++位置;
                    continue;
                }
                //块注释
                if (字符 == '/' && 位置 + 1 < 文本.size() && 文本[位置 + 1] == '*')
                {
                    位置 += 2;
                    while (位置 + 1 < 文本.size() && !(文本[位置] == '*' && 文本[位置 + 1] == '/'))
                    {
                        if (文本[位置] == '\n')
                            ++行号;
                        ++位置;
                    }
                    位置 = (位置 + 1 < 文本.size()) ? 位置 + 2 : 文本.size();
                    continue;
                }
                //字面量
                if (字符 == '"' || 字符 == '\'')
                {
                    跳过字面量(文本, 位置, 行号);
                    continue;
                }
                //非标识符起点直接跳过
                if (!是标识符字符(字符))
                {
                    ++位置;
                    continue;
                }

                const int 宏行 = 行号;
                std::string 词;
                读取标识符(文本, 位置, 词);
                //非测试宏不解析
                if (!是测试宏(词))
                    continue;

                //解析宏参数（套件, 用例）
                std::size_t 游标 = 位置;
                int 游标行 = 行号;
                if (!跳过空白与注释(文本, 游标, 游标行) || 游标 >= 文本.size() || 文本[游标] != '(')
                    continue;
                ++游标;
                if (!跳过空白与注释(文本, 游标, 游标行))
                    continue;
                std::string 套件名;
                if (!读取标识符(文本, 游标, 套件名))
                    continue;
                if (!跳过空白与注释(文本, 游标, 游标行) || 游标 >= 文本.size() || 文本[游标] != ',')
                    continue;
                ++游标;
                if (!跳过空白与注释(文本, 游标, 游标行))
                    continue;
                std::string 用例名;
                if (!读取标识符(文本, 游标, 用例名))
                    continue;
                if (!跳过空白与注释(文本, 游标, 游标行) || 游标 >= 文本.size() || 文本[游标] != ')')
                    continue;
                ++游标;
                //定位函数体左花括号
                if (!跳过空白与注释(文本, 游标, 游标行) || 游标 >= 文本.size() || 文本[游标] != '{')
                    continue;
                ++游标;
                int 体结束行 = 0;
                if (!匹配函数体(文本, 游标, 游标行, 体结束行))
                    continue;

                //登记条目
                用例源码条目 条目 = 模板条目;
                条目.宏名 = 词;
                条目.套件 = 套件名;
                条目.用例 = 用例名;
                条目.起始行 = 宏行;
                条目.结束行 = 体结束行;
                条目.行数 = 体结束行 - 宏行 + 1;
                输出.push_back(std::move(条目));

                //从函数体之后继续扫描
                位置 = 游标;
                行号 = 游标行;
            }
        }

        //是否测试源码扩展名
        bool 是源码扩展名(const std::filesystem::path& 路径)
        {
            std::string 扩展 = 编码_路径到utf8(路径.extension());
            std::transform(扩展.begin(), 扩展.end(), 扩展.begin(),
                [](unsigned char 字符) { return static_cast<char>(std::tolower(字符)); });
            return 扩展 == ".cpp" || 扩展 == ".cc" || 扩展 == ".cxx" ||
                扩展 == ".h" || 扩展 == ".hpp";
        }

        //读取整个文件（去掉 UTF-8 BOM）
        bool 读取整个文件(const std::filesystem::path& 路径, std::string& 输出)
        {
            std::ifstream 流(路径, std::ios::binary);
            //文件打不开
            if (!流.is_open())
                return false;
            std::string 内容((std::istreambuf_iterator<char>(流)), std::istreambuf_iterator<char>());
            输出 = std::move(内容);
            //去 BOM
            if (输出.size() >= 3 && static_cast<unsigned char>(输出[0]) == 0xEF &&
                static_cast<unsigned char>(输出[1]) == 0xBB &&
                static_cast<unsigned char>(输出[2]) == 0xBF)
                输出.erase(0, 3);
            return true;
        }

        //扫描单个测试包的测试源码
        void 扫描包(const 测试包& 包, std::vector<用例源码条目>& 输出)
        {
            //没有测试源码目录的包跳过
            if (包.测试源码目录.empty())
                return;
            std::error_code 目录错误;
            //测试源码目录不存在
            if (!std::filesystem::is_directory(包.测试源码目录, 目录错误))
                return;

            const std::filesystem::path 根 = 包.测试源码目录;
            for (std::filesystem::recursive_directory_iterator 迭代(根, 目录错误), 结束;
                !目录错误 && 迭代 != 结束; 迭代.increment(目录错误))
            {
                std::error_code 项错误;
                //只处理常规文件
                if (!迭代->is_regular_file(项错误) || 项错误)
                    continue;
                //只处理源码扩展名
                if (!是源码扩展名(迭代->path()))
                    continue;
                std::string 文本;
                if (!读取整个文件(迭代->path(), 文本))
                    continue;

                //展示路径相对测试源码目录
                std::error_code 相对错误;
                std::filesystem::path 相对 = std::filesystem::relative(迭代->path(), 根, 相对错误);
                if (相对错误 || 相对.empty())
                    相对 = 迭代->path().filename();

                用例源码条目 模板条目;
                模板条目.包标识 = 包.标识;
                模板条目.文件路径 = 迭代->path();
                模板条目.显示路径 = 编码_路径到utf8(相对);
                解析文件(模板条目, 文本, 输出);
            }
        }

        //扫描全部测试包并按稳定顺序整理
        std::vector<用例源码条目> 扫描包表(const std::vector<测试包>& 包表)
        {
            std::vector<用例源码条目> 结果;
            for (const 测试包& 包 : 包表)
                扫描包(包, 结果);
            //包 → 套件 → 用例 → 起始行
            std::sort(结果.begin(), 结果.end(),
                [](const 用例源码条目& 左, const 用例源码条目& 右)
                {
                    if (左.包标识 != 右.包标识)
                        return 左.包标识 < 右.包标识;
                    if (左.套件 != 右.套件)
                        return 左.套件 < 右.套件;
                    if (左.用例 != 右.用例)
                        return 左.用例 < 右.用例;
                    return 左.起始行 < 右.起始行;
                });
            return 结果;
        }

        //后台索引器（单线程，任务合并为「最近一次请求」）
        class 后台索引器
        {
        public:
            //全局单例
            static 后台索引器& 实例(void)
            {
                static 后台索引器 对象;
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
            后台索引器(void)
            {
                线程 = std::thread([this]() { 循环(); });
            }

            //析构：通知退出并等待线程收尾
            ~后台索引器(void)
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

                    //扫描完成后整体替换快照
                    std::vector<用例源码条目> 新结果 = 扫描包表(包表);
                    {
                        std::lock_guard<std::mutex> 锁(全局锁);
                        条目表 = std::make_shared<const std::vector<用例源码条目>>(std::move(新结果));
                        最近包表 = 包表;
                        已扫描 = true;
                    }

                    //若又来了新请求，保持「扫描中」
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

    //扫描全部测试包的测试源码（同步）
    void 用例源码索引_扫描(const std::vector<测试包>& 包表)
    {
        //锁外完成文件扫描
        std::vector<用例源码条目> 新结果 = 扫描包表(包表);

        //收尾时短暂持锁替换快照
        std::lock_guard<std::mutex> 锁(全局锁);
        条目表 = std::make_shared<const std::vector<用例源码条目>>(std::move(新结果));
        最近包表 = 包表;
        已扫描 = true;
    }

    //异步扫描
    void 用例源码索引_扫描_异步(const std::vector<测试包>& 包表)
    {
        后台索引器::实例().请求(包表);
    }

    //用上次扫描的包表重新扫描（异步）
    void 用例源码索引_重新扫描_异步(void)
    {
        std::vector<测试包> 包表;
        {
            std::lock_guard<std::mutex> 锁(全局锁);
            //尚未扫描过就没有可重扫的包表
            if (!已扫描)
                return;
            包表 = 最近包表;
        }
        后台索引器::实例().请求(std::move(包表));
    }

    //是否正在后台扫描
    bool 用例源码索引_是否扫描中(void)
    {
        return 后台索引器::实例().正在扫描();
    }

    //取当前条目表快照
    用例源码条目表 用例源码索引_快照(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        return 条目表;
    }

    //读取整个源码文件（按行拆分）
    bool 用例源码_文件读取(const std::filesystem::path& 路径, std::vector<std::string>& 行表)
    {
        行表.clear();
        std::string 文本;
        if (!读取整个文件(路径, 文本))
            return false;
        std::size_t 起点 = 0;
        while (起点 < 文本.size())
        {
            const std::size_t 换行 = 文本.find('\n', 起点);
            std::size_t 终点 = (换行 == std::string::npos) ? 文本.size() : 换行;
            //去掉行尾回车
            if (终点 > 起点 && 文本[终点 - 1] == '\r')
                --终点;
            行表.push_back(文本.substr(起点, 终点 - 起点));
            //最后一行没有换行符
            if (换行 == std::string::npos)
                break;
            起点 = 换行 + 1;
        }
        return true;
    }
}
