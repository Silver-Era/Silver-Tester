//测试构建 —— 实现（声明见 测试构建.h）
#include "测试构建.h"

//子进程执行
#include "进程执行.h"
//UTF-8 路径换算
#include "编码.h"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <system_error>
#include <vector>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //取文本末尾若干字符（用于错误提示附带构建输出）
        std::string 尾部_截取(const std::string& 文本, std::size_t 上限)
        {
            //长度未超限直接返回
            if (文本.size() <= 上限)
                return 文本;
            return 文本.substr(文本.size() - 上限);
        }

        //在 PATH 中查找可执行文件（返回空表示未找到）
        std::filesystem::path 可执行文件_查找(const wchar_t* 名称)
        {
            wchar_t 缓冲[MAX_PATH] = {};
            const DWORD 长度 = ::SearchPathW(nullptr, 名称, nullptr, MAX_PATH, 缓冲, nullptr);
            //未找到或缓冲区不足
            if (长度 == 0 || 长度 >= MAX_PATH)
                return {};
            return std::filesystem::path(std::wstring(缓冲, 长度));
        }

        //取构建失败时的输出摘要（优先 stderr）
        std::string 构建输出摘要(const 执行结果& 结果)
        {
            const std::string& 文本 = 结果.标准错误.empty() ? 结果.标准输出 : 结果.标准错误;
            return 尾部_截取(文本, 4000);
        }

        //执行一次 cmake 调用
        bool cmake_执行(const std::filesystem::path& cmake路径,
            const std::vector<std::string>& 参数,
            const std::filesystem::path& 工作目录,
            int 超时毫秒, bool 详细, const char* 阶段, std::string& 错误)
        {
            //逐行打印构建输出
            auto 行处理 = [详细, 阶段](const std::string& 行, bool)
            {
                if (详细)
                    std::printf("[%s] %s\n", 阶段, 行.c_str());
            };

            执行结果 结果;
            std::string 启动错误;
            if (!进程_执行(cmake路径, 参数, 工作目录, 超时毫秒, 结果, 启动错误, 行处理))
            {
                错误 = std::string(阶段) + " 无法启动：";
                错误 += 启动错误.empty() ? "未知错误" : 启动错误;
                return false;
            }
            //超时
            if (结果.超时)
            {
                错误 = std::string(阶段) + " 超时（" + std::to_string(超时毫秒) + " ms）\n"
                    + 构建输出摘要(结果);
                return false;
            }
            //非零退出码
            if (结果.退出码 != 0)
            {
                错误 = std::string(阶段) + " 失败（退出码 "
                    + std::to_string(结果.退出码) + "）\n" + 构建输出摘要(结果);
                return false;
            }
            return true;
        }
    }

    //测试包可执行文件是否存在
    bool 测试包_可执行文件存在(const 测试包& 包)
    {
        std::error_code 错误码;
        return std::filesystem::is_regular_file(包.可执行文件, 错误码);
    }

    //确保可执行文件存在
    bool 测试包_构建(测试包& 包, bool 详细, std::string& 错误)
    {
        //已存在无需构建
        if (测试包_可执行文件存在(包))
            return true;
        //未配置构建方式
        if (!包.有构建配置)
        {
            错误 = "测试包可执行文件不存在且未配置 build："
                + 编码_路径到utf8(包.可执行文件);
            return false;
        }

        //构建目录必须存在
        std::error_code 错误码;
        if (!std::filesystem::is_directory(包.构建.目录, 错误码))
        {
            错误 = "测试包构建目录不存在："
                + 编码_路径到utf8(包.构建.目录);
            return false;
        }

        //查找 cmake
        const std::filesystem::path cmake路径 = 可执行文件_查找(L"cmake.exe");
        if (cmake路径.empty())
        {
            错误 = "未在 PATH 中找到 cmake.exe，请安装 CMake 或先进入开发者命令行环境";
            return false;
        }

        //可选：先执行配置预设
        if (!包.构建.配置预设.empty())
        {
            std::vector<std::string> 参数{ "--preset", 包.构建.配置预设 };
            if (!cmake_执行(cmake路径, 参数, 包.构建.目录, 包.构建.超时毫秒,
                详细, "配置", 错误))
                return false;
        }

        //构建参数
        std::vector<std::string> 参数{ "--build" };
        if (!包.构建.构建预设.empty())
        {
            参数.push_back("--preset");
            参数.push_back(包.构建.构建预设);
        }
        else
            参数.push_back(".");
        //指定目标
        if (!包.构建.目标.empty())
        {
            参数.push_back("--target");
            参数.push_back(包.构建.目标);
        }
        //追加配置参数
        参数.insert(参数.end(), 包.构建.附加参数.begin(), 包.构建.附加参数.end());

        if (!cmake_执行(cmake路径, 参数, 包.构建.目录, 包.构建.超时毫秒,
            详细, "构建", 错误))
            return false;

        //构建后再次检查
        if (!测试包_可执行文件存在(包))
        {
            错误 = "构建完成但可执行文件仍不存在："
                + 编码_路径到utf8(包.可执行文件);
            return false;
        }
        return true;
    }
}
