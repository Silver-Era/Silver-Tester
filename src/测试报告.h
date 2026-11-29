//测试报告 —— 声明（由运行记录导出 JUnit XML 与 HTML 摘要）
#pragma once

#include "运行记录.h"

#include <filesystem>
#include <string>


//银测命名空间
namespace 银测
{
    //写出 JUnit XML（CI 通用格式）
    bool 测试报告_写出JUnit(const 运行记录& 记录, const std::filesystem::path& 路径,
        std::string& 错误);

    //写出 HTML 摘要
    bool 测试报告_写出HTML(const 运行记录& 记录, const std::filesystem::path& 路径,
        std::string& 错误);
}
