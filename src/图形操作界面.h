//图形操作界面 —— 声明（SilverTester 自带 SDL3 + Vulkan + ImGui 宿主）
#pragma once

#include "测试运行器.h"
#include "测试选择模型.h"

#include <vector>


//银测命名空间
namespace 银测
{
    //运行图形操作界面（常驻窗口，直到用户关闭或点「退出界面」）
    //返回 false 表示窗口 / Vulkan / ImGui 初始化失败
    bool 图形操作界面_运行(Test_Selection_Model& 模型, std::vector<运行包> 包表, bool 详细 = false);
}
