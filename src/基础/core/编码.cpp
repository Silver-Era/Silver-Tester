//编码 —— 实现（声明见 编码.h）
#include "编码.h"

#include <windows.h>


//银测命名空间
namespace 银测
{
    //宽字符转 UTF-8
    std::string 编码_宽到utf8(const std::wstring& 文本)
    {
        //空串直接返回
        if (文本.empty())
            return std::string();
        //按 UTF-8 计算所需长度
        const int 长度 = ::WideCharToMultiByte(CP_UTF8, 0, 文本.data(),
            static_cast<int>(文本.size()), nullptr, 0, nullptr, nullptr);
        //长度非法视为转换失败
        if (长度 <= 0)
            return std::string();
        //转换并返回
        std::string 结果(static_cast<size_t>(长度), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, 文本.data(), static_cast<int>(文本.size()),
            结果.data(), 长度, nullptr, nullptr);
        return 结果;
    }

    //UTF-8 转宽字符
    std::wstring 编码_utf8到宽(const std::string& 文本)
    {
        //空串直接返回
        if (文本.empty())
            return std::wstring();
        //按 UTF-16 计算所需长度
        const int 长度 = ::MultiByteToWideChar(CP_UTF8, 0, 文本.data(),
            static_cast<int>(文本.size()), nullptr, 0);
        //长度非法视为转换失败
        if (长度 <= 0)
            return std::wstring();
        //转换并返回
        std::wstring 结果(static_cast<size_t>(长度), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, 文本.data(), static_cast<int>(文本.size()),
            结果.data(), 长度);
        return 结果;
    }

    //UTF-8 文本转文件系统路径
    std::filesystem::path 编码_utf8到路径(const std::string& 文本)
    {
        return std::filesystem::path(编码_utf8到宽(文本));
    }

    //文件系统路径转 UTF-8 文本
    std::string 编码_路径到utf8(const std::filesystem::path& 路径)
    {
        return 编码_宽到utf8(路径.wstring());
    }
}
