//退出等待判定 —— 声明（测试结束后是否停住等待用户）
#pragma once

#include <string>


//银测命名空间
namespace 银测
{
    //判断测试跑完后是否需要停住等待用户关闭窗口
    //选择模式：window / console / off
    //命令行带过滤：命令行出现 --gtest_* 参数
    //显式选择器：命令行显式指定了 --selector=
    bool 需要等待退出(const std::string& 选择模式, bool 命令行带过滤, bool 显式选择器);
}
