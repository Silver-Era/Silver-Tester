//编码 —— 声明（UTF-8 / 宽字符 / filesystem::path 的统一转换）
#pragma once

#include <filesystem>
#include <string>


//银测命名空间
namespace 银测
{
    //宽字符转 UTF-8
    std::string 编码_宽到utf8(const std::wstring& 文本);

    //UTF-8 转宽字符
    std::wstring 编码_utf8到宽(const std::string& 文本);

    //UTF-8 文本转文件系统路径（避免窄字符构造按系统 ANSI 解释）
    std::filesystem::path 编码_utf8到路径(const std::string& 文本);

    //文件系统路径转 UTF-8 文本
    std::string 编码_路径到utf8(const std::filesystem::path& 路径);
}
