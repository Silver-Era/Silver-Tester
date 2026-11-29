//进程执行 —— 声明（子进程拉起、输出捕获、超时终止）
#pragma once

#include <filesystem>
#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //子进程执行结果
    struct 执行结果
    {
        //进程退出码（启动失败为 -1）
        int 退出码 = -1;
        //是否因超时被强制结束
        bool 超时 = false;
        //标准输出（UTF-8 原始字节）
        std::string 标准输出;
        //标准错误（UTF-8 原始字节）
        std::string 标准错误;
    };

    //执行一个子进程并捕获其输出
    bool 进程_执行(const std::filesystem::path& 程序,
                   const std::vector<std::string>& 参数,
                   const std::filesystem::path& 工作目录,
                   int 超时毫秒,
                   执行结果& 输出,
                   std::string& 错误);
}
