//测试器设置 —— 声明（用户偏好持久化，目前含运行记录目录）
#pragma once

#include "并行配置.h"

#include <filesystem>
#include <string>


//银测命名空间
namespace 银测
{
    //测试器用户设置
    struct 测试器设置
    {
        //运行记录根目录（空表示使用默认目录）
        std::filesystem::path 记录目录;
        //全局并行配置
        并行全局 并行;
    };

    //初始化设置模块（指定配置文件路径，并读取已有设置）
    void 设置_初始化(const std::filesystem::path& 配置文件);

    //默认运行记录目录（程序目录/运行记录）
    std::filesystem::path 设置_默认记录目录(void);

    //取当前设置（内存缓存副本）
    测试器设置 设置_读取(void);

    //保存设置到配置文件
    bool 设置_保存(const 测试器设置& 设置, std::string& 错误);
}
