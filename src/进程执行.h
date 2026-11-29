//进程执行 —— 声明（子进程拉起、输出捕获、超时终止）
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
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
        //是否因外部停止请求被强制结束
        bool 已停止 = false;
        //标准输出（UTF-8 原始字节）
        std::string 标准输出;
        //标准错误（UTF-8 原始字节）
        std::string 标准错误;
    };

    //逐行输出回调（行文本不含换行；错误流标记是否来自 stderr）
    using 输出行回调 = std::function<void(const std::string& 行, bool 错误流)>;

    //执行一个子进程并捕获其输出
    //行回调：可选，读到完整一行时实时触发
    //停止标志：可选，置位后立即终止子进程
    bool 进程_执行(const std::filesystem::path& 程序,
                   const std::vector<std::string>& 参数,
                   const std::filesystem::path& 工作目录,
                   int 超时毫秒,
                   执行结果& 输出,
                   std::string& 错误,
                   const 输出行回调& 行回调 = {},
                   const std::atomic<bool>* 停止标志 = nullptr);
}
