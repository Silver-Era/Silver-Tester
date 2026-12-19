//图形操作界面 —— 声明（SilverTester 自带 SDL3 + Vulkan + ImGui 宿主）
#pragma once

#include "测试运行器.h"
#include "测试选择模型.h"

#include <cstdint>
#include <filesystem>
#include <vector>


//银测命名空间
namespace 银测
{
    //无头截图选项
    struct 截图选项
    {
        //输出 PNG 路径
        std::filesystem::path 路径;
        //截图宽高（像素）
        uint32_t 宽 = 1280;
        uint32_t 高 = 800;
        //渲染多少帧后截图（默认 3 帧，等待字体与布局稳定）
        uint32_t 帧数 = 3;
    };

    //运行图形操作界面（常驻窗口，直到用户关闭或点「退出界面」）
    //截图非空时使用隐藏窗口，在指定帧后回读交换链图像并保存 PNG，然后退出
    //返回 false 表示窗口 / Vulkan / ImGui 初始化失败，或截图保存失败
    bool 图形操作界面_运行(Test_Selection_Model& 模型, std::vector<运行包> 包表,
        bool 详细 = false, const 截图选项* 截图 = nullptr);
}
