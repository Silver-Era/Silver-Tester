//测试构建 —— 声明（可执行文件缺失时按清单 build 段编译测试源码）
#pragma once

#include "测试包.h"

#include <string>


//银测命名空间
namespace 银测
{
    //测试包可执行文件是否存在
    bool 测试包_可执行文件存在(const 测试包& 包);

    //确保可执行文件存在：缺失且配置了 build 段时执行构建
    //详细为真时把构建输出逐行打印到控制台
    bool 测试包_构建(测试包& 包, bool 详细, std::string& 错误);
}
