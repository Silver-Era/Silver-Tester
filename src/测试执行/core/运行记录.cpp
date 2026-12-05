//运行记录 —— 实现（JSON 落盘、索引追加、git 提交哈希快照）
#include "运行记录.h"

//UTF-8 与本地路径互转
#include "编码.h"

#include "nlohmann/json.hpp"

#include <windows.h>

#include <algorithm>
#include <ctime>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <utility>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //保护运行记录根目录
        std::mutex 全局锁;
        //运行记录根目录（为空表示尚未设置，使用当前目录下「运行记录」）
        std::filesystem::path 根目录;

        //索引文件名
        const char* 索引文件名 = "索引.jsonl";

        //取当前生效的记录根目录
        std::filesystem::path 根目录取(void)
        {
            std::lock_guard<std::mutex> 锁(全局锁);
            //未设置时退回当前目录
            if (根目录.empty())
                return std::filesystem::current_path() / 编码_utf8到路径("运行记录");
            return 根目录;
        }

        //取记录根目录（加锁拷贝）
        std::filesystem::path 根目录设置拷贝(const std::filesystem::path& 目录)
        {
            std::lock_guard<std::mutex> 锁(全局锁);
            根目录 = 目录;
            return 根目录;
        }

        //去掉首尾空白
        std::string 去空白(const std::string& 文本)
        {
            std::size_t 起 = 0;
            std::size_t 终 = 文本.size();
            while (起 < 终 && (文本[起] == ' ' || 文本[起] == '\t' ||
                文本[起] == '\r' || 文本[起] == '\n'))
                ++起;
            while (终 > 起 && (文本[终 - 1] == ' ' || 文本[终 - 1] == '\t' ||
                文本[终 - 1] == '\r' || 文本[终 - 1] == '\n'))
                --终;
            return 文本.substr(起, 终 - 起);
        }

        //读取整个文本文件
        std::string 读取文本(const std::filesystem::path& 路径)
        {
            std::ifstream 流(路径, std::ios::binary);
            //打不开视为空
            if (!流.is_open())
                return {};
            std::string 文本((std::istreambuf_iterator<char>(流)), std::istreambuf_iterator<char>());
            return 文本;
        }

        //读取源码仓库的 HEAD 提交哈希（直接读 .git，避免依赖 git 命令）
        std::string 仓库提交哈希(const std::filesystem::path& 仓库)
        {
            //空路径或目录不存在
            if (仓库.empty())
                return {};
            std::error_code 错误;
            std::filesystem::path git目录 = 仓库 / ".git";
            //.git 为文件时（工作树 / 子模块）按 gitdir 跳转
            if (std::filesystem::is_regular_file(git目录, 错误))
            {
                const std::string 内容 = 去空白(读取文本(git目录));
                const std::string 前缀 = "gitdir:";
                //按 gitdir 指向定位真实目录
                if (内容.rfind(前缀, 0) == 0)
                {
                    std::filesystem::path 指向 = 编码_utf8到路径(去空白(内容.substr(前缀.size())));
                    git目录 = 指向.is_absolute() ? 指向 : (仓库 / 指向);
                }
            }
            //不是目录说明不是 git 仓库
            if (!std::filesystem::is_directory(git目录, 错误))
                return {};

            const std::string HEAD = 去空白(读取文本(git目录 / "HEAD"));
            const std::string 引用前缀 = "ref:";
            //引用形式：ref: refs/heads/main
            if (HEAD.rfind(引用前缀, 0) == 0)
            {
                const std::string 引用 = 去空白(HEAD.substr(引用前缀.size()));
                //先读松散引用
                const std::string 松散 = 去空白(读取文本(git目录 / 编码_utf8到路径(引用)));
                if (!松散.empty())
                    return 松散;
                //再查 packed-refs
                std::istringstream 流(读取文本(git目录 / "packed-refs"));
                std::string 行;
                while (std::getline(流, 行))
                {
                    const std::size_t 空格 = 行.find(' ');
                    //每行格式：<哈希> <引用>
                    if (空格 == std::string::npos)
                        continue;
                    if (去空白(行.substr(空格 + 1)) == 引用)
                        return 去空白(行.substr(0, 空格));
                }
                return {};
            }
            //游离头指针直接是哈希
            return HEAD;
        }

        //取主机名
        std::string 主机名取(void)
        {
            wchar_t 缓冲[256] = {};
            DWORD 长度 = static_cast<DWORD>(sizeof(缓冲) / sizeof(缓冲[0]));
            if (::GetComputerNameW(缓冲, &长度))
                return 编码_宽到utf8(std::wstring(缓冲, 长度));
            return {};
        }

        //取构建配置名
        std::string 构建配置取(void)
        {
#ifdef _DEBUG
            return "Debug";
#else
            return "Release";
#endif
        }

        //状态转文本
        const char* 状态文本(Case_Status 状态)
        {
            if (状态 == Case_Status::Failed)
                return "failed";
            if (状态 == Case_Status::Skipped)
                return "skipped";
            return "passed";
        }

        //文本转状态
        Case_Status 状态解析(const std::string& 文本)
        {
            if (文本 == "failed")
                return Case_Status::Failed;
            if (文本 == "skipped")
                return Case_Status::Skipped;
            return Case_Status::Passed;
        }

        //记录转 JSON
        nlohmann::json 序列化(const 运行记录& 记录, const std::string& 时间)
        {
            nlohmann::json 根;
            根["schema"] = 记录.格式版本;
            根["time"] = 时间;
            根["round"] = 记录.轮号;
            根["elapsed_ms"] = 记录.耗时毫秒;

            nlohmann::json 汇总;
            汇总["total"] = 记录.汇总.total;
            汇总["passed"] = 记录.汇总.passed;
            汇总["failed"] = 记录.汇总.failed;
            汇总["skipped"] = 记录.汇总.skipped;
            汇总["flaky"] = 记录.汇总.不稳定数;
            汇总["ms"] = 记录.汇总.elapsed_ms;
            根["summary"] = std::move(汇总);

            nlohmann::json 环境;
            环境["config"] = 记录.环境.构建配置;
            环境["host"] = 记录.环境.主机名;
            环境["packages"] = nlohmann::json::array();
            for (const 包环境& 包 : 记录.环境.包环境集)
            {
                nlohmann::json 项;
                项["id"] = 包.标识;
                项["repo"] = 包.源码仓库;
                项["commit"] = 包.提交哈希;
                环境["packages"].push_back(std::move(项));
            }
            根["environment"] = std::move(环境);

            根["errors"] = 记录.包级错误;

            根["cases"] = nlohmann::json::array();
            for (const Case_Result& 用例 : 记录.用例)
            {
                nlohmann::json 项;
                项["suite"] = 用例.suite;
                项["name"] = 用例.name;
                项["status"] = 状态文本(用例.status);
                项["flaky"] = 用例.不稳定;
                项["ms"] = 用例.elapsed_ms;
                if (!用例.failures.empty())
                    项["failures"] = 用例.failures;
                根["cases"].push_back(std::move(项));
            }
            return 根;
        }

        //索引项转 JSON
        nlohmann::json 索引序列化(const 运行记录索引项& 项)
        {
            nlohmann::json 结果;
            结果["path"] = 编码_路径到utf8(项.路径);
            结果["time"] = 项.时间;
            结果["round"] = 项.轮号;
            结果["total"] = 项.总数;
            结果["passed"] = 项.通过;
            结果["failed"] = 项.失败;
            结果["skipped"] = 项.跳过;
            结果["ms"] = 项.耗时毫秒;
            return 结果;
        }
    }

    //设置运行记录根目录
    void 运行记录_目录设置(const std::filesystem::path& 目录)
    {
        根目录设置拷贝(目录);
    }

    //取运行记录根目录
    std::filesystem::path 运行记录_目录获取(void)
    {
        return 根目录取();
    }

    //取当前本地时间文本
    std::string 运行记录_当前时间(void)
    {
        std::time_t 当前 = std::time(nullptr);
        std::tm 本地{};
        localtime_s(&本地, &当前);
        char 缓冲[32] = {};
        std::strftime(缓冲, sizeof(缓冲), "%Y-%m-%d %H:%M:%S", &本地);
        return 缓冲;
    }

    //采集环境快照
    void 运行记录_环境采集(const std::vector<测试包>& 包表, 运行环境& 环境)
    {
        环境.构建配置 = 构建配置取();
        环境.主机名 = 主机名取();
        环境.包环境集.clear();

        //同一仓库只取一次哈希
        std::unordered_map<std::string, std::string> 哈希缓存;
        for (const 测试包& 包 : 包表)
        {
            包环境 项;
            项.标识 = 包.标识;
            项.源码仓库 = 编码_路径到utf8(包.源码仓库);
            //有源码仓库才取提交哈希
            if (!包.源码仓库.empty())
            {
                const auto 命中 = 哈希缓存.find(项.源码仓库);
                if (命中 != 哈希缓存.end())
                    项.提交哈希 = 命中->second;
                else
                {
                    项.提交哈希 = 仓库提交哈希(包.源码仓库);
                    哈希缓存[项.源码仓库] = 项.提交哈希;
                }
            }
            环境.包环境集.push_back(std::move(项));
        }
    }

    //保存一轮记录
    bool 运行记录_保存(const 运行记录& 记录, std::filesystem::path& 路径, std::string& 错误)
    {
        //时间缺失时补当前时间
        const std::string 时间 = 记录.时间.empty() ? 运行记录_当前时间() : 记录.时间;
        //日期目录取日期部分
        const std::string 日期 = 时间.size() >= 10 ? 时间.substr(0, 10) : "未知日期";
        //文件名取时分秒并去掉冒号
        std::string 时分秒 = 时间.size() >= 19 ? 时间.substr(11, 8) : "000000";
        for (char& 字符 : 时分秒)
        {
            if (字符 == ':')
                字符 = '-';
        }

        const std::filesystem::path 目录 = 根目录取() / 编码_utf8到路径(日期);
        std::error_code 目录错误;
        std::filesystem::create_directories(目录, 目录错误);
        //目录创建失败
        if (目录错误)
        {
            错误 = "创建运行记录目录失败：" + 目录错误.message();
            return false;
        }

        std::filesystem::path 文件 = 目录 /
            编码_utf8到路径(时分秒 + "_第" + std::to_string(记录.轮号) + "轮.json");
        //同名文件已存在时追加序号
        std::error_code 存在错误;
        int 序号 = 1;
        while (std::filesystem::exists(文件, 存在错误) && !存在错误)
        {
            文件 = 目录 / 编码_utf8到路径(时分秒 + "_第" +
                std::to_string(记录.轮号) + "轮_" + std::to_string(序号) + ".json");
            ++序号;
        }

        //写记录 JSON
        {
            std::ofstream 流(文件, std::ios::binary | std::ios::trunc);
            //文件打不开
            if (!流.is_open())
            {
                错误 = "无法写入运行记录：" + 编码_路径到utf8(文件);
                return false;
            }
            流 << 序列化(记录, 时间).dump(2);
            //写入失败
            if (!流.good())
            {
                错误 = "写入运行记录失败：" + 编码_路径到utf8(文件);
                return false;
            }
        }

        //追加索引行
        {
            运行记录索引项 索引项;
            索引项.路径 = 文件;
            索引项.时间 = 时间;
            索引项.轮号 = 记录.轮号;
            索引项.总数 = 记录.汇总.total;
            索引项.通过 = 记录.汇总.passed;
            索引项.失败 = 记录.汇总.failed;
            索引项.跳过 = 记录.汇总.skipped;
            索引项.耗时毫秒 = 记录.汇总.elapsed_ms;

            std::ofstream 流(根目录取() / 编码_utf8到路径(索引文件名),
                std::ios::binary | std::ios::app);
            //索引写不进去不影响主记录
            if (流.is_open())
                流 << 索引序列化(索引项).dump() << "\n";
        }

        路径 = 文件;
        return true;
    }

    //读取历史索引
    bool 运行记录_历史扫描(std::vector<运行记录索引项>& 列表, std::string& 错误)
    {
        列表.clear();
        const std::filesystem::path 索引路径 = 根目录取() / 编码_utf8到路径(索引文件名);
        std::ifstream 流(索引路径, std::ios::binary);
        //尚无索引视为空历史
        if (!流.is_open())
            return true;
        std::string 行;
        while (std::getline(流, 行))
        {
            const std::string 去空 = 去空白(行);
            //跳过空行
            if (去空.empty())
                continue;
            const nlohmann::json 项 = nlohmann::json::parse(去空, nullptr, false);
            //坏行跳过
            if (项.is_discarded())
                continue;
            运行记录索引项 索引项;
            索引项.路径 = 编码_utf8到路径(项.value("path", std::string{}));
            索引项.时间 = 项.value("time", std::string{});
            索引项.轮号 = 项.value("round", static_cast<uint64_t>(0));
            索引项.总数 = 项.value("total", static_cast<uint64_t>(0));
            索引项.通过 = 项.value("passed", static_cast<uint64_t>(0));
            索引项.失败 = 项.value("failed", static_cast<uint64_t>(0));
            索引项.跳过 = 项.value("skipped", static_cast<uint64_t>(0));
            索引项.耗时毫秒 = 项.value("ms", static_cast<int64_t>(0));
            列表.push_back(std::move(索引项));
        }
        //时间从新到旧；同一时刻轮号大的在前
        std::sort(列表.begin(), 列表.end(),
            [](const 运行记录索引项& 左, const 运行记录索引项& 右)
            {
                if (左.时间 != 右.时间)
                    return 左.时间 > 右.时间;
                return 左.轮号 > 右.轮号;
            });
        return true;
    }

    //读取单份记录
    bool 运行记录_读取(const std::filesystem::path& 路径, 运行记录& 记录, std::string& 错误)
    {
        std::ifstream 流(路径, std::ios::binary);
        //文件打不开
        if (!流.is_open())
        {
            错误 = "无法打开运行记录：" + 编码_路径到utf8(路径);
            return false;
        }
        const nlohmann::json 根 = nlohmann::json::parse(流, nullptr, false);
        //格式损坏
        if (根.is_discarded())
        {
            错误 = "运行记录格式损坏：" + 编码_路径到utf8(路径);
            return false;
        }

        记录 = 运行记录{};
        记录.格式版本 = 根.value("schema", 1);
        记录.时间 = 根.value("time", std::string{});
        记录.轮号 = 根.value("round", static_cast<uint64_t>(0));
        记录.耗时毫秒 = 根.value("elapsed_ms", static_cast<int64_t>(0));

        if (根.contains("summary"))
        {
            const nlohmann::json& 汇总 = 根["summary"];
            记录.汇总.total = 汇总.value("total", static_cast<uint64_t>(0));
            记录.汇总.passed = 汇总.value("passed", static_cast<uint64_t>(0));
            记录.汇总.failed = 汇总.value("failed", static_cast<uint64_t>(0));
            记录.汇总.skipped = 汇总.value("skipped", static_cast<uint64_t>(0));
            记录.汇总.不稳定数 = 汇总.value("flaky", static_cast<uint64_t>(0));
            记录.汇总.elapsed_ms = 汇总.value("ms", static_cast<int64_t>(0));
            记录.汇总.round = 记录.轮号;
        }
        if (根.contains("environment"))
        {
            const nlohmann::json& 环境 = 根["environment"];
            记录.环境.构建配置 = 环境.value("config", std::string{});
            记录.环境.主机名 = 环境.value("host", std::string{});
            if (环境.contains("packages") && 环境["packages"].is_array())
            {
                for (const auto& 项 : 环境["packages"])
                {
                    包环境 包;
                    包.标识 = 项.value("id", std::string{});
                    包.源码仓库 = 项.value("repo", std::string{});
                    包.提交哈希 = 项.value("commit", std::string{});
                    记录.环境.包环境集.push_back(std::move(包));
                }
            }
        }
        if (根.contains("errors") && 根["errors"].is_array())
        {
            for (const auto& 项 : 根["errors"])
                记录.包级错误.push_back(项.get<std::string>());
        }
        if (根.contains("cases") && 根["cases"].is_array())
        {
            for (const auto& 项 : 根["cases"])
            {
                Case_Result 用例;
                用例.suite = 项.value("suite", std::string{});
                用例.name = 项.value("name", std::string{});
                用例.status = 状态解析(项.value("status", std::string("passed")));
                用例.不稳定 = 项.value("flaky", false);
                用例.elapsed_ms = 项.value("ms", static_cast<int64_t>(0));
                if (项.contains("failures") && 项["failures"].is_array())
                {
                    for (const auto& 行 : 项["failures"])
                        用例.failures.push_back(行.get<std::string>());
                }
                记录.用例.push_back(std::move(用例));
            }
        }
        return true;
    }
}
