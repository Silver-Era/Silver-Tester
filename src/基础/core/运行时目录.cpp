//运行时目录 —— 实现（声明见 运行时目录.h）
#include "运行时目录.h"

//UTF-8 路径换算
#include "编码.h"

#include <mutex>
#include <system_error>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //运行时目录名
        const wchar_t* 目录名 = L".SilverTest";
        //保护运行时根目录
        std::mutex 全局锁;
        //运行时根目录（空表示尚未设置）
        std::filesystem::path 根目录;
    }

    //设置运行时根目录
    void 运行时目录_设置(const std::filesystem::path& 目录)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        根目录 = 目录.lexically_normal();
    }

    //取运行时根目录
    std::filesystem::path 运行时目录_获取(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        //未设置时退回当前目录下的 .SilverTest
        if (根目录.empty())
            return (std::filesystem::current_path() / 目录名).lexically_normal();
        return 根目录;
    }

    //运行时目录是否存在
    bool 运行时目录_存在(void)
    {
        std::error_code 错误码;
        return std::filesystem::is_directory(运行时目录_获取(), 错误码);
    }

    //取运行时目录下的子路径
    std::filesystem::path 运行时路径_获取(const std::string& 相对)
    {
        return (运行时目录_获取() / 编码_utf8到路径(相对)).lexically_normal();
    }
}
