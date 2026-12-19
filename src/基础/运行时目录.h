//运行时目录 —— 声明（.SilverTest 基准路径与存在性检查）
#pragma once

#include <filesystem>
#include <string>


//银测命名空间
namespace 银测
{
    //设置运行时根目录（启动时由主程序调用）
    void 运行时目录_设置(const std::filesystem::path& 目录);

    //取运行时根目录（未设置时退回「当前目录/.SilverTest」）
    std::filesystem::path 运行时目录_获取(void);

    //运行时目录是否存在（消费者应提前创建，本模块不自动创建）
    bool 运行时目录_存在(void);

    //取运行时目录下的子路径（不创建）
    std::filesystem::path 运行时路径_获取(const std::string& 相对);
}
