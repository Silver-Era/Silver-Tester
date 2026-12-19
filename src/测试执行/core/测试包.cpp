//测试包 —— 实现（声明见 测试包.h）
#include "测试包.h"

//并行配置解析
#include "并行调度.h"

#include "编码.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //读取整份文本文件
        bool 文件_读取(const std::filesystem::path& 路径, std::string& 输出, std::string& 错误)
        {
            std::ifstream 输入(路径, std::ios::binary);
            //若文件无法打开
            if (!输入)
            {
                错误 = "无法打开清单：" + 编码_路径到utf8(路径);
                return false;
            }
            std::ostringstream 缓冲;
            缓冲 << 输入.rdbuf();
            输出 = 缓冲.str();
            return true;
        }

        //解析清单中的路径（相对路径以清单所在目录为基准）
        std::filesystem::path 相对路径_解析(const std::filesystem::path& 基准目录, const std::string& 文本)
        {
            //先按 UTF-8 得到路径，避免中文被当作系统 ANSI
            std::filesystem::path 路径 = 编码_utf8到路径(文本);
            //相对路径补上基准目录
            if (路径.is_relative())
                路径 = 基准目录 / 路径;
            return 路径.lexically_normal();
        }

        //取字符串字段（类型不符或缺失时用缺省值）
        std::string 字段_字符串(const nlohmann::json& 对象, const char* 键, const std::string& 缺省)
        {
            const auto 迭代 = 对象.find(键);
            //字段缺失或不是字符串
            if (迭代 == 对象.end() || !迭代->is_string())
                return 缺省;
            return 迭代->get<std::string>();
        }
    }

    //读取一份测试包清单
    bool 测试包_读取(const std::filesystem::path& 清单路径, 测试包& 输出, std::string& 错误)
    {
        //读取清单文本
        std::string 文本;
        if (!文件_读取(清单路径, 文本, 错误))
            return false;

        //解析 JSON
        nlohmann::json 根;
        try
        {
            根 = nlohmann::json::parse(文本);
        }
        catch (const std::exception& 异常)
        {
            错误 = "清单 JSON 解析失败：" + 编码_路径到utf8(清单路径) + "：" + 异常.what();
            return false;
        }

        //包标识必填
        输出.标识 = 字段_字符串(根, "id", "");
        if (输出.标识.empty())
        {
            错误 = "清单缺少 id：" + 编码_路径到utf8(清单路径);
            return false;
        }

        //可执行文件必填
        const std::string 可执行 = 字段_字符串(根, "executable", "");
        if (可执行.empty())
        {
            错误 = "清单缺少 executable：" + 编码_路径到utf8(清单路径);
            return false;
        }

        //基础字段
        const std::filesystem::path 清单目录 = 清单路径.parent_path();
        输出.名称 = 字段_字符串(根, "display", 输出.标识);
        输出.可执行文件 = 相对路径_解析(清单目录, 可执行);
        输出.清单路径 = 清单路径;

        //工作目录缺省为可执行文件所在目录
        const std::string 工作目录 = 字段_字符串(根, "working_directory", "");
        输出.工作目录 = 工作目录.empty()
            ? 输出.可执行文件.parent_path()
            : 相对路径_解析(清单目录, 工作目录);

        //超时与显卡标记
        const auto 超时字段 = 根.find("timeout_ms");
        if (超时字段 != 根.end() && 超时字段->is_number_integer())
            输出.超时毫秒 = 超时字段->get<int>();
        const auto 显卡字段 = 根.find("needs_gpu");
        if (显卡字段 != 根.end() && 显卡字段->is_boolean())
            输出.需要显卡 = 显卡字段->get<bool>();

        //附加参数
        输出.附加参数.clear();
        const auto 参数字段 = 根.find("args");
        if (参数字段 != 根.end() && 参数字段->is_array())
        {
            for (const auto& 项 : *参数字段)
            {
                //只收字符串参数
                if (项.is_string())
                    输出.附加参数.push_back(项.get<std::string>());
            }
        }

        //源码追踪配置
        const std::string 源码仓库 = 字段_字符串(根, "source_repo", "");
        输出.源码仓库 = 源码仓库.empty()
            ? std::filesystem::path()
            : 相对路径_解析(清单目录, 源码仓库);
        const std::string 测试源码 = 字段_字符串(根, "tests_src", "");
        输出.测试源码目录 = 测试源码.empty()
            ? std::filesystem::path()
            : 相对路径_解析(清单目录, 测试源码);
        const std::string 追踪清单 = 字段_字符串(根, "track", "");
        输出.追踪清单 = 追踪清单.empty()
            ? std::filesystem::path()
            : 相对路径_解析(清单目录, 追踪清单);

        //源码根（仓库相对路径，统一为正斜杠）
        输出.源码根集.clear();
        const auto 源码根字段 = 根.find("source_roots");
        if (源码根字段 != 根.end() && 源码根字段->is_array())
        {
            for (const auto& 项 : *源码根字段)
            {
                //只收字符串
                if (!项.is_string())
                    continue;
                std::string 路径 = 项.get<std::string>();
                std::replace(路径.begin(), 路径.end(), '\\', '/');
                //去掉开头的 ./
                while (路径.rfind("./", 0) == 0)
                    路径.erase(0, 2);
                if (!路径.empty())
                    输出.源码根集.push_back(std::move(路径));
            }
        }

        //并行执行覆盖
        输出.并行 = 并行覆盖{};
        输出.有并行配置 = false;
        const auto 并行字段 = 根.find("parallel");
        if (并行字段 != 根.end())
        {
            std::string 并行错误;
            if (!并行覆盖_解析(*并行字段, 输出.并行, 并行错误))
            {
                错误 = "清单 parallel 配置无效：" + 编码_路径到utf8(清单路径) + "：" + 并行错误;
                return false;
            }
            输出.有并行配置 = true;
        }

        //构建配置（清单 build 字段）
        输出.构建 = 构建配置{};
        输出.有构建配置 = false;
        const auto 构建字段 = 根.find("build");
        if (构建字段 != 根.end())
        {
            //build 必须是对象
            if (!构建字段->is_object())
            {
                错误 = "清单 build 配置无效（应为对象）：" + 编码_路径到utf8(清单路径);
                return false;
            }
            const std::string 构建目录 = 字段_字符串(*构建字段, "directory", "");
            if (构建目录.empty())
            {
                错误 = "清单 build 缺少 directory：" + 编码_路径到utf8(清单路径);
                return false;
            }
            输出.构建.目录 = 相对路径_解析(清单目录, 构建目录);
            输出.构建.配置预设 = 字段_字符串(*构建字段, "configure_preset", "");
            输出.构建.构建预设 = 字段_字符串(*构建字段, "preset", "");

            //可选构建目标
            输出.构建.目标 = 字段_字符串(*构建字段, "target", "");

            //构建超时
            const auto 构建超时字段 = 构建字段->find("timeout_ms");
            if (构建超时字段 != 构建字段->end() && 构建超时字段->is_number_integer())
                输出.构建.超时毫秒 = 构建超时字段->get<int>();

            //额外构建参数
            输出.构建.附加参数.clear();
            const auto 构建参数字段 = 构建字段->find("args");
            if (构建参数字段 != 构建字段->end() && 构建参数字段->is_array())
            {
                for (const auto& 项 : *构建参数字段)
                {
                    //只收字符串参数
                    if (项.is_string())
                        输出.构建.附加参数.push_back(项.get<std::string>());
                }
            }
            输出.有构建配置 = true;
        }

        //可执行文件是否存在由调用方在自动构建后检查
        return true;
    }

    //扫描目录下全部清单
    std::vector<测试包> 测试包_扫描(const std::filesystem::path& 目录, std::vector<std::string>& 错误集)
    {
        std::vector<测试包> 结果;
        std::error_code 错误码;
        //目录不存在直接记为错误
        if (!std::filesystem::is_directory(目录, 错误码))
        {
            错误集.push_back("测试包目录不存在：" + 编码_路径到utf8(目录));
            return 结果;
        }

        //收集清单文件
        std::vector<std::filesystem::path> 清单集;
        for (const auto& 项 : std::filesystem::directory_iterator(目录, 错误码))
        {
            //只收 .json 文件
            if (!项.is_regular_file() || 项.path().extension() != ".json")
                continue;
            //追踪清单不是测试包清单，跳过
            const std::wstring 文件名 = 项.path().filename().wstring();
            if (文件名.size() >= 11 &&
                文件名.compare(文件名.size() - 11, 11, L".track.json") == 0)
                continue;
            清单集.push_back(项.path());
        }
        //按路径排序，保证每次输出一致
        std::sort(清单集.begin(), 清单集.end());

        //逐份读取
        for (const auto& 清单 : 清单集)
        {
            测试包 包;
            std::string 错误;
            //单份失败不影响其余包
            if (测试包_读取(清单, 包, 错误))
                结果.push_back(std::move(包));
            else
                错误集.push_back(错误);
        }
        return 结果;
    }
}
