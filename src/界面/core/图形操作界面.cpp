//图形操作界面 —— 实现（SDL3 + Vulkan + Dear ImGui 自建宿主，零引擎依赖）
#include "图形操作界面.h"

#include "测试界面.h"
#include "源码追踪.h"
//UTF-8 路径显示
#include "编码.h"

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_vulkan.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <vulkan/vulkan.h>

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //窗口尺寸与标题
        const uint32_t 窗口宽度 = 1280;
        const uint32_t 窗口高度 = 800;
        const char* 窗口标题 = "SilverTester · 白银测试台";
        //中文字体像素大小
        const float 字体像素大小 = 19.0f;
        //同时在途的帧数
        const uint32_t 在途帧数 = 2;
        //ImGui 后端自建描述符池时的采样图像描述符数
        const uint32_t 描述符池规模 = 64;

        //交换链相关资源
        struct 交换链资源
        {
            //交换链
            VkSwapchainKHR 交换链 = VK_NULL_HANDLE;
            //图像格式与范围
            VkFormat 格式 = VK_FORMAT_B8G8R8A8_SRGB;
            VkExtent2D 范围{};
            //交换链图像与其视图
            std::vector<VkImage> 图像;
            std::vector<VkImageView> 视图;
            //帧缓冲
            std::vector<VkFramebuffer> 帧缓冲;
        };

        //图形上下文
        struct 图形上下文
        {
            //窗口与 Vulkan 对象
            SDL_Window* 窗口 = nullptr;
            VkInstance 实例 = VK_NULL_HANDLE;
            VkSurfaceKHR 表面 = VK_NULL_HANDLE;
            VkPhysicalDevice 物理设备 = VK_NULL_HANDLE;
            VkDevice 设备 = VK_NULL_HANDLE;
            uint32_t 图形队列族 = 0;
            uint32_t 呈现队列族 = 0;
            VkQueue 图形队列 = VK_NULL_HANDLE;
            VkQueue 呈现队列 = VK_NULL_HANDLE;
            //渲染通道（格式稳定，跨交换链重建保留）
            VkRenderPass 渲染通道 = VK_NULL_HANDLE;
            //交换链资源
            交换链资源 交换链;
            //命令池与每帧命令缓冲
            VkCommandPool 命令池 = VK_NULL_HANDLE;
            std::vector<VkCommandBuffer> 命令缓冲;
            //同步对象
            std::vector<VkSemaphore> 图像可用;
            std::vector<VkSemaphore> 渲染完成;
            std::vector<VkFence> 帧栅栏;
            //当前帧序号
            uint32_t 帧序号 = 0;
            //窗口尺寸变化待重建
            bool 需重建 = false;
            //截图回读缓冲（仅截图模式创建）
            VkBuffer 截图缓冲 = VK_NULL_HANDLE;
            VkDeviceMemory 截图内存 = VK_NULL_HANDLE;
            void* 截图映射 = nullptr;
            VkDeviceSize 截图大小 = 0;
        };

        //收集候选中文字体路径
        std::vector<std::string> 收集候选字体路径()
        {
            std::vector<std::string> 候选;
#ifdef _WIN32
            std::string 字体目录;
            //优先用 %WINDIR% 定位字体目录
            if (const char* 系统目录 = std::getenv("WINDIR"))
                字体目录 = std::string(系统目录) + "/Fonts/";
            else
                字体目录 = "C:/Windows/Fonts/";

            候选.push_back(字体目录 + "msyh.ttc");
            候选.push_back(字体目录 + "msyhbd.ttc");
            候选.push_back(字体目录 + "msyhl.ttc");
            候选.push_back(字体目录 + "Deng.ttf");
            候选.push_back(字体目录 + "simhei.ttf");
            候选.push_back(字体目录 + "simsun.ttc");
            候选.push_back(字体目录 + "simkai.ttf");
#else
            候选.push_back("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc");
            候选.push_back("/usr/share/fonts/truetype/wqy/wqy-microhei.ttc");
#endif
            return 候选;
        }

        //尝试加载中文字体
        bool 加载中文字体(float 像素大小)
        {
            ImGuiIO& io = ImGui::GetIO();

            //合并中文全范围与界面特殊符号
            ImFontGlyphRangesBuilder 字形构建器;
            字形构建器.AddRanges(io.Fonts->GetGlyphRangesChineseFull());
            字形构建器.AddChar(0x266A);
            字形构建器.AddChar(0x2022);
            字形构建器.AddChar(0x2026);
            字形构建器.AddChar(0x2713);
            ImVector<ImWchar> 字形范围;
            字形构建器.BuildRanges(&字形范围);

            //按优先级尝试候选字体
            for (const std::string& 路径 : 收集候选字体路径())
            {
                std::error_code 错误码;
                if (!std::filesystem::is_regular_file(std::filesystem::path(路径), 错误码))
                    continue;
                if (io.Fonts->AddFontFromFileTTF(路径.c_str(), 像素大小, nullptr, 字形范围.Data) != nullptr)
                    return true;
            }
            return false;
        }

        //渐变三段色
        const ImVec4 渐变顶端色(0.05f, 0.11f, 0.26f, 1.00f);
        const ImVec4 渐变中段色(0.12f, 0.28f, 0.55f, 1.00f);
        const ImVec4 渐变底端色(0.26f, 0.52f, 0.85f, 1.00f);

        //应用蓝色主题
        void 应用蓝色主题()
        {
            ImGuiStyle& 样式 = ImGui::GetStyle();
            ImVec4* 颜色 = 样式.Colors;

            //窗口底色全透明：让背景绘制列表里的蓝色渐变透出来
            颜色[ImGuiCol_WindowBg] = ImVec4(0.10f, 0.22f, 0.44f, 0.00f);
            颜色[ImGuiCol_ChildBg] = ImVec4(0.08f, 0.18f, 0.38f, 0.55f);
            颜色[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.25f, 0.50f, 0.98f);
            颜色[ImGuiCol_Border] = ImVec4(0.55f, 0.78f, 1.00f, 0.55f);
            颜色[ImGuiCol_Text] = ImVec4(0.96f, 0.98f, 1.00f, 1.00f);
            颜色[ImGuiCol_TextDisabled] = ImVec4(0.72f, 0.82f, 0.95f, 1.00f);
            颜色[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.33f, 0.62f, 1.00f);
            颜色[ImGuiCol_FrameBgHovered] = ImVec4(0.22f, 0.44f, 0.76f, 1.00f);
            颜色[ImGuiCol_FrameBgActive] = ImVec4(0.28f, 0.52f, 0.84f, 1.00f);
            颜色[ImGuiCol_Button] = ImVec4(0.20f, 0.44f, 0.80f, 1.00f);
            颜色[ImGuiCol_ButtonHovered] = ImVec4(0.32f, 0.60f, 0.94f, 1.00f);
            颜色[ImGuiCol_ButtonActive] = ImVec4(0.15f, 0.35f, 0.68f, 1.00f);
            颜色[ImGuiCol_Header] = ImVec4(0.24f, 0.48f, 0.82f, 0.95f);
            颜色[ImGuiCol_HeaderHovered] = ImVec4(0.34f, 0.60f, 0.92f, 1.00f);
            颜色[ImGuiCol_HeaderActive] = ImVec4(0.20f, 0.42f, 0.74f, 1.00f);
            颜色[ImGuiCol_CheckMark] = ImVec4(0.62f, 0.86f, 1.00f, 1.00f);
            颜色[ImGuiCol_SliderGrab] = ImVec4(0.40f, 0.68f, 0.96f, 1.00f);
            颜色[ImGuiCol_ScrollbarBg] = ImVec4(0.08f, 0.18f, 0.38f, 0.80f);
            颜色[ImGuiCol_ScrollbarGrab] = ImVec4(0.28f, 0.54f, 0.86f, 1.00f);
            颜色[ImGuiCol_TitleBg] = ImVec4(0.16f, 0.36f, 0.68f, 1.00f);
            颜色[ImGuiCol_TitleBgActive] = ImVec4(0.24f, 0.48f, 0.82f, 1.00f);

            //柔和圆角与内边距
            样式.WindowRounding = 8.0f;
            样式.FrameRounding = 5.0f;
            样式.GrabRounding = 5.0f;
            样式.WindowPadding = ImVec2(12.0f, 12.0f);
            样式.FramePadding = ImVec2(8.0f, 5.0f);
            样式.ItemSpacing = ImVec2(8.0f, 6.0f);
        }

        //绘制蓝色渐变背景
        void 绘制蓝色渐变背景()
        {
            const ImGuiViewport* 视口 = ImGui::GetMainViewport();
            const ImVec2 左上 = 视口->Pos;
            const float 宽度 = 视口->Size.x;
            const float 中段 = 视口->Size.y * 0.5f;

            const ImU32 顶端色 = ImGui::GetColorU32(渐变顶端色);
            const ImU32 中段色 = ImGui::GetColorU32(渐变中段色);
            const ImU32 底端色 = ImGui::GetColorU32(渐变底端色);

            ImDrawList* 绘制列表 = ImGui::GetBackgroundDrawList();
            绘制列表->AddRectFilledMultiColor(左上,
                ImVec2(左上.x + 宽度, 左上.y + 中段),
                顶端色, 顶端色, 中段色, 中段色);
            绘制列表->AddRectFilledMultiColor(
                ImVec2(左上.x, 左上.y + 中段),
                ImVec2(左上.x + 宽度, 左上.y + 视口->Size.y),
                中段色, 中段色, 底端色, 底端色);
        }

        //创建 Vulkan 实例
        bool 实例_创建(图形上下文& 上下文)
        {
            //SDL 给出窗口所需的实例扩展
            Uint32 扩展数 = 0;
            const char* const* 扩展 = SDL_Vulkan_GetInstanceExtensions(&扩展数);
            if (扩展 == nullptr || 扩展数 == 0)
            {
                std::fprintf(stderr, "图形界面：SDL_Vulkan_GetInstanceExtensions 失败\n");
                return false;
            }

            VkApplicationInfo 应用{};
            应用.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
            应用.pApplicationName = "SilverTester";
            应用.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
            应用.pEngineName = "SilverTester";
            应用.engineVersion = VK_MAKE_VERSION(0, 1, 0);
            应用.apiVersion = VK_API_VERSION_1_1;

            VkInstanceCreateInfo 创建{};
            创建.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
            创建.pApplicationInfo = &应用;
            创建.enabledExtensionCount = 扩展数;
            创建.ppEnabledExtensionNames = 扩展;

            //创建失败直接报错
            if (vkCreateInstance(&创建, nullptr, &上下文.实例) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：vkCreateInstance 失败\n");
                return false;
            }
            return true;
        }

        //选择物理设备与队列族
        bool 物理设备_选择(图形上下文& 上下文)
        {
            uint32_t 数量 = 0;
            vkEnumeratePhysicalDevices(上下文.实例, &数量, nullptr);
            if (数量 == 0)
            {
                std::fprintf(stderr, "图形界面：没有可用的 Vulkan 物理设备\n");
                return false;
            }
            std::vector<VkPhysicalDevice> 设备表(数量);
            vkEnumeratePhysicalDevices(上下文.实例, &数量, 设备表.data());

            for (const VkPhysicalDevice 设备 : 设备表)
            {
                uint32_t 队列族数 = 0;
                vkGetPhysicalDeviceQueueFamilyProperties(设备, &队列族数, nullptr);
                std::vector<VkQueueFamilyProperties> 队列族(队列族数);
                vkGetPhysicalDeviceQueueFamilyProperties(设备, &队列族数, 队列族.data());

                int 图形族 = -1;
                int 呈现族 = -1;
                for (uint32_t i = 0; i < 队列族数; ++i)
                {
                    //图形队列
                    if ((队列族[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && 图形族 < 0)
                        图形族 = static_cast<int>(i);
                    //呈现支持
                    VkBool32 支持呈现 = VK_FALSE;
                    vkGetPhysicalDeviceSurfaceSupportKHR(设备, i, 上下文.表面, &支持呈现);
                    if (支持呈现 && 呈现族 < 0)
                        呈现族 = static_cast<int>(i);
                }

                //两个族都找到即采用
                if (图形族 >= 0 && 呈现族 >= 0)
                {
                    上下文.物理设备 = 设备;
                    上下文.图形队列族 = static_cast<uint32_t>(图形族);
                    上下文.呈现队列族 = static_cast<uint32_t>(呈现族);
                    return true;
                }
            }

            std::fprintf(stderr, "图形界面：未找到同时支持图形与呈现的队列族\n");
            return false;
        }

        //创建逻辑设备与队列
        bool 设备_创建(图形上下文& 上下文)
        {
            //队列创建信息（同族只建一次）
            std::vector<uint32_t> 族列表 = { 上下文.图形队列族 };
            if (上下文.呈现队列族 != 上下文.图形队列族)
                族列表.push_back(上下文.呈现队列族);

            const float 优先级 = 1.0f;
            std::vector<VkDeviceQueueCreateInfo> 队列创建;
            for (const uint32_t 族 : 族列表)
            {
                VkDeviceQueueCreateInfo 项{};
                项.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
                项.queueFamilyIndex = 族;
                项.queueCount = 1;
                项.pQueuePriorities = &优先级;
                队列创建.push_back(项);
            }

            VkPhysicalDeviceFeatures 特性{};
            const char* 扩展[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };

            VkDeviceCreateInfo 创建{};
            创建.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
            创建.queueCreateInfoCount = static_cast<uint32_t>(队列创建.size());
            创建.pQueueCreateInfos = 队列创建.data();
            创建.pEnabledFeatures = &特性;
            创建.enabledExtensionCount = 1;
            创建.ppEnabledExtensionNames = 扩展;

            //创建失败直接报错
            if (vkCreateDevice(上下文.物理设备, &创建, nullptr, &上下文.设备) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：vkCreateDevice 失败\n");
                return false;
            }

            //取队列句柄
            vkGetDeviceQueue(上下文.设备, 上下文.图形队列族, 0, &上下文.图形队列);
            vkGetDeviceQueue(上下文.设备, 上下文.呈现队列族, 0, &上下文.呈现队列);
            return true;
        }

        //创建渲染通道
        bool 渲染通道_创建(图形上下文& 上下文, VkFormat 格式)
        {
            VkAttachmentDescription 附件{};
            附件.format = 格式;
            附件.samples = VK_SAMPLE_COUNT_1_BIT;
            附件.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            附件.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            附件.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            附件.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            附件.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            附件.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

            VkAttachmentReference 引用{};
            引用.attachment = 0;
            引用.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

            VkSubpassDescription 子通道{};
            子通道.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            子通道.colorAttachmentCount = 1;
            子通道.pColorAttachments = &引用;

            VkSubpassDependency 依赖{};
            依赖.srcSubpass = VK_SUBPASS_EXTERNAL;
            依赖.dstSubpass = 0;
            依赖.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            依赖.srcAccessMask = 0;
            依赖.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            依赖.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

            VkRenderPassCreateInfo 创建{};
            创建.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
            创建.attachmentCount = 1;
            创建.pAttachments = &附件;
            创建.subpassCount = 1;
            创建.pSubpasses = &子通道;
            创建.dependencyCount = 1;
            创建.pDependencies = &依赖;

            //创建失败直接报错
            if (vkCreateRenderPass(上下文.设备, &创建, nullptr, &上下文.渲染通道) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：vkCreateRenderPass 失败\n");
                return false;
            }
            return true;
        }

        //销毁交换链相关资源
        void 交换链_销毁(图形上下文& 上下文)
        {
            //先等设备空闲，避免销毁在途资源
            if (上下文.设备 != VK_NULL_HANDLE)
                vkDeviceWaitIdle(上下文.设备);

            for (VkFramebuffer 帧缓冲 : 上下文.交换链.帧缓冲)
                vkDestroyFramebuffer(上下文.设备, 帧缓冲, nullptr);
            for (VkImageView 视图 : 上下文.交换链.视图)
                vkDestroyImageView(上下文.设备, 视图, nullptr);
            if (上下文.交换链.交换链 != VK_NULL_HANDLE)
                vkDestroySwapchainKHR(上下文.设备, 上下文.交换链.交换链, nullptr);

            上下文.交换链 = 交换链资源{};
        }

        //创建交换链
        bool 交换链_创建(图形上下文& 上下文)
        {
            交换链资源& 资源 = 上下文.交换链;

            //查询表面能力
            VkSurfaceCapabilitiesKHR 能力{};
            vkGetPhysicalDeviceSurfaceCapabilitiesKHR(上下文.物理设备, 上下文.表面, &能力);

            //选择格式：优先 B8G8R8A8_SRGB（与旧引擎呈现口径一致），其次 UNORM
            uint32_t 格式数 = 0;
            vkGetPhysicalDeviceSurfaceFormatsKHR(上下文.物理设备, 上下文.表面, &格式数, nullptr);
            std::vector<VkSurfaceFormatKHR> 格式表(格式数);
            vkGetPhysicalDeviceSurfaceFormatsKHR(上下文.物理设备, 上下文.表面, &格式数, 格式表.data());

            资源.格式 = 格式表.empty() ? VK_FORMAT_B8G8R8A8_SRGB : 格式表[0].format;
            VkColorSpaceKHR 色彩空间 = 格式表.empty() ? VK_COLOR_SPACE_SRGB_NONLINEAR_KHR : 格式表[0].colorSpace;
            const VkFormat 候选格式表[2] = { VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_B8G8R8A8_UNORM };
            bool 格式已选定 = false;
            for (const VkFormat 候选 : 候选格式表)
            {
                for (const auto& 项 : 格式表)
                {
                    if (项.format != 候选)
                        continue;
                    资源.格式 = 项.format;
                    色彩空间 = 项.colorSpace;
                    格式已选定 = true;
                    break;
                }
                //候选格式命中即停止
                if (格式已选定)
                    break;
            }

            //范围：优先用表面当前范围
            if (能力.currentExtent.width != UINT32_MAX)
            {
                资源.范围 = 能力.currentExtent;
            }
            else
            {
                int 宽 = 0;
                int 高 = 0;
                SDL_GetWindowSizeInPixels(上下文.窗口, &宽, &高);
                资源.范围.width = std::clamp(static_cast<uint32_t>(宽), 能力.minImageExtent.width, 能力.maxImageExtent.width);
                资源.范围.height = std::clamp(static_cast<uint32_t>(高), 能力.minImageExtent.height, 能力.maxImageExtent.height);
            }

            //图像数
            uint32_t 图像数 = 能力.minImageCount + 1;
            if (能力.maxImageCount > 0 && 图像数 > 能力.maxImageCount)
                图像数 = 能力.maxImageCount;

            VkSwapchainCreateInfoKHR 创建{};
            创建.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
            创建.surface = 上下文.表面;
            创建.minImageCount = 图像数;
            创建.imageFormat = 资源.格式;
            创建.imageColorSpace = 色彩空间;
            创建.imageExtent = 资源.范围;
            创建.imageArrayLayers = 1;
            创建.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

            //队列族不同则用并发模式
            const uint32_t 族索引[] = { 上下文.图形队列族, 上下文.呈现队列族 };
            if (上下文.图形队列族 != 上下文.呈现队列族)
            {
                创建.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
                创建.queueFamilyIndexCount = 2;
                创建.pQueueFamilyIndices = 族索引;
            }
            else
            {
                创建.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            }

            创建.preTransform = 能力.currentTransform;
            创建.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
            创建.presentMode = VK_PRESENT_MODE_FIFO_KHR;
            创建.clipped = VK_TRUE;

            //创建失败直接报错
            if (vkCreateSwapchainKHR(上下文.设备, &创建, nullptr, &资源.交换链) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：vkCreateSwapchainKHR 失败\n");
                return false;
            }

            //取图像并建视图
            uint32_t 实际数 = 0;
            vkGetSwapchainImagesKHR(上下文.设备, 资源.交换链, &实际数, nullptr);
            资源.图像.resize(实际数);
            vkGetSwapchainImagesKHR(上下文.设备, 资源.交换链, &实际数, 资源.图像.data());

            资源.视图.resize(实际数);
            for (uint32_t i = 0; i < 实际数; ++i)
            {
                VkImageViewCreateInfo 视图创建{};
                视图创建.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                视图创建.image = 资源.图像[i];
                视图创建.viewType = VK_IMAGE_VIEW_TYPE_2D;
                视图创建.format = 资源.格式;
                视图创建.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                视图创建.subresourceRange.levelCount = 1;
                视图创建.subresourceRange.layerCount = 1;
                //视图创建失败直接报错
                if (vkCreateImageView(上下文.设备, &视图创建, nullptr, &资源.视图[i]) != VK_SUCCESS)
                {
                    std::fprintf(stderr, "图形界面：vkCreateImageView 失败\n");
                    return false;
                }
            }

            //渲染通道首次创建（格式稳定，后续重建复用）
            if (上下文.渲染通道 == VK_NULL_HANDLE)
            {
                if (!渲染通道_创建(上下文, 资源.格式))
                    return false;
            }

            //帧缓冲
            资源.帧缓冲.resize(实际数);
            for (uint32_t i = 0; i < 实际数; ++i)
            {
                VkFramebufferCreateInfo 创建信息{};
                创建信息.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
                创建信息.renderPass = 上下文.渲染通道;
                创建信息.attachmentCount = 1;
                创建信息.pAttachments = &资源.视图[i];
                创建信息.width = 资源.范围.width;
                创建信息.height = 资源.范围.height;
                创建信息.layers = 1;
                //帧缓冲创建失败直接报错
                if (vkCreateFramebuffer(上下文.设备, &创建信息, nullptr, &资源.帧缓冲[i]) != VK_SUCCESS)
                {
                    std::fprintf(stderr, "图形界面：vkCreateFramebuffer 失败\n");
                    return false;
                }
            }
            return true;
        }

        //命令与同步对象创建
        bool 命令与同步_创建(图形上下文& 上下文)
        {
            //命令池
            VkCommandPoolCreateInfo 池创建{};
            池创建.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
            池创建.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            池创建.queueFamilyIndex = 上下文.图形队列族;
            if (vkCreateCommandPool(上下文.设备, &池创建, nullptr, &上下文.命令池) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：vkCreateCommandPool 失败\n");
                return false;
            }

            //每帧命令缓冲
            上下文.命令缓冲.resize(在途帧数);
            VkCommandBufferAllocateInfo 分配{};
            分配.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            分配.commandPool = 上下文.命令池;
            分配.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            分配.commandBufferCount = 在途帧数;
            if (vkAllocateCommandBuffers(上下文.设备, &分配, 上下文.命令缓冲.data()) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：vkAllocateCommandBuffers 失败\n");
                return false;
            }

            //信号量与栅栏
            上下文.图像可用.resize(在途帧数);
            上下文.渲染完成.resize(上下文.交换链.图像.size());
            上下文.帧栅栏.resize(在途帧数);

            VkSemaphoreCreateInfo 信号量创建{};
            信号量创建.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            VkFenceCreateInfo 栅栏创建{};
            栅栏创建.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            栅栏创建.flags = VK_FENCE_CREATE_SIGNALED_BIT;

            for (uint32_t i = 0; i < 在途帧数; ++i)
            {
                if (vkCreateSemaphore(上下文.设备, &信号量创建, nullptr, &上下文.图像可用[i]) != VK_SUCCESS ||
                    vkCreateFence(上下文.设备, &栅栏创建, nullptr, &上下文.帧栅栏[i]) != VK_SUCCESS)
                {
                    std::fprintf(stderr, "图形界面：同步对象创建失败\n");
                    return false;
                }
            }
            for (size_t i = 0; i < 上下文.交换链.图像.size(); ++i)
            {
                if (vkCreateSemaphore(上下文.设备, &信号量创建, nullptr, &上下文.渲染完成[i]) != VK_SUCCESS)
                {
                    std::fprintf(stderr, "图形界面：呈现信号量创建失败\n");
                    return false;
                }
            }
            return true;
        }

        //查找满足需求的内存类型
        uint32_t 内存类型_查找(const 图形上下文& 上下文, uint32_t 允许位, VkMemoryPropertyFlags 需求)
        {
            VkPhysicalDeviceMemoryProperties 属性{};
            vkGetPhysicalDeviceMemoryProperties(上下文.物理设备, &属性);
            for (uint32_t 序号 = 0; 序号 < 属性.memoryTypeCount; ++序号)
            {
                if ((允许位 & (1u << 序号)) != 0 &&
                    (属性.memoryTypes[序号].propertyFlags & 需求) == 需求)
                    return 序号;
            }
            return UINT32_MAX;
        }

        //创建截图回读缓冲（主机可见）
        bool 截图缓冲_创建(图形上下文& 上下文, uint32_t 宽, uint32_t 高)
        {
            上下文.截图大小 = static_cast<VkDeviceSize>(宽) * 高 * 4;

            VkBufferCreateInfo 创建{};
            创建.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            创建.size = 上下文.截图大小;
            创建.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            创建.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            if (vkCreateBuffer(上下文.设备, &创建, nullptr, &上下文.截图缓冲) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：截图缓冲创建失败\n");
                return false;
            }

            VkMemoryRequirements 需求{};
            vkGetBufferMemoryRequirements(上下文.设备, 上下文.截图缓冲, &需求);
            VkMemoryAllocateInfo 分配{};
            分配.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            分配.allocationSize = 需求.size;
            分配.memoryTypeIndex = 内存类型_查找(上下文, 需求.memoryTypeBits,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            if (分配.memoryTypeIndex == UINT32_MAX)
            {
                std::fprintf(stderr, "图形界面：未找到可用的截图内存类型\n");
                return false;
            }
            if (vkAllocateMemory(上下文.设备, &分配, nullptr, &上下文.截图内存) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：截图内存分配失败\n");
                return false;
            }
            if (vkBindBufferMemory(上下文.设备, 上下文.截图缓冲, 上下文.截图内存, 0) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：截图缓冲绑定内存失败\n");
                return false;
            }
            if (vkMapMemory(上下文.设备, 上下文.截图内存, 0, VK_WHOLE_SIZE, 0,
                 &上下文.截图映射) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：截图内存映射失败\n");
                return false;
            }
            return true;
        }

        //把 BGRA8 像素保存为 PNG（WIC，无外部依赖）
        bool 图像_保存PNG(const std::filesystem::path& 路径, uint32_t 宽, uint32_t 高,
            const void* 像素, std::string& 错误)
        {
            //输出目录不存在时先创建
            std::error_code 目录错误;
            if (!路径.parent_path().empty())
                std::filesystem::create_directories(路径.parent_path(), 目录错误);

            //COM 初始化（SDL 可能已初始化；模式冲突时沿用已有模式）
            const HRESULT 初始化 = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            const bool 需要反初始化 = SUCCEEDED(初始化);
            if (FAILED(初始化) && 初始化 != RPC_E_CHANGED_MODE)
            {
                错误 = "COM 初始化失败";
                return false;
            }

            bool 成功 = false;
            do
            {
                Microsoft::WRL::ComPtr<IWICImagingFactory> 工厂;
                if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                    CLSCTX_INPROC_SERVER, IID_PPV_ARGS(工厂.GetAddressOf()))))
                {
                    错误 = "创建 WIC 工厂失败";
                    break;
                }

                Microsoft::WRL::ComPtr<IWICStream> 流;
                if (FAILED(工厂->CreateStream(流.GetAddressOf())) ||
                    FAILED(流->InitializeFromFilename(路径.c_str(), GENERIC_WRITE)))
                {
                    错误 = "无法写入截图文件：" + 编码_路径到utf8(路径);
                    break;
                }

                Microsoft::WRL::ComPtr<IWICBitmapEncoder> 编码器;
                if (FAILED(工厂->CreateEncoder(GUID_ContainerFormatPng, nullptr,
                    编码器.GetAddressOf())) ||
                    FAILED(编码器->Initialize(流.Get(), WICBitmapEncoderNoCache)))
                {
                    错误 = "创建 PNG 编码器失败";
                    break;
                }

                Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> 帧;
                Microsoft::WRL::ComPtr<IPropertyBag2> 属性;
                if (FAILED(编码器->CreateNewFrame(帧.GetAddressOf(), 属性.GetAddressOf())) ||
                    FAILED(帧->Initialize(属性.Get())))
                {
                    错误 = "创建 PNG 帧失败";
                    break;
                }
                if (FAILED(帧->SetSize(宽, 高)))
                {
                    错误 = "设置截图尺寸失败";
                    break;
                }

                WICPixelFormatGUID 格式 = GUID_WICPixelFormat32bppBGRA;
                if (FAILED(帧->SetPixelFormat(&格式)))
                {
                    错误 = "设置截图像素格式失败";
                    break;
                }
                if (FAILED(帧->WritePixels(高, 宽 * 4, static_cast<UINT>(宽 * 4 * 高),
                    const_cast<BYTE*>(static_cast<const BYTE*>(像素)))))
                {
                    错误 = "写入截图像素失败";
                    break;
                }
                if (FAILED(帧->Commit()) || FAILED(编码器->Commit()))
                {
                    错误 = "提交 PNG 截图失败";
                    break;
                }
                成功 = true;
            } while (false);

            //仅在本函数完成初始化时反初始化
            if (需要反初始化)
                ::CoUninitialize();
            return 成功;
        }

        //释放全部图形资源
        void 图形资源_释放(图形上下文& 上下文)
        {
            if (上下文.设备 != VK_NULL_HANDLE)
                vkDeviceWaitIdle(上下文.设备);

            //同步对象
            for (VkSemaphore 项 : 上下文.图像可用)
                if (项 != VK_NULL_HANDLE)
                    vkDestroySemaphore(上下文.设备, 项, nullptr);
            for (VkSemaphore 项 : 上下文.渲染完成)
                if (项 != VK_NULL_HANDLE)
                    vkDestroySemaphore(上下文.设备, 项, nullptr);
            for (VkFence 项 : 上下文.帧栅栏)
                if (项 != VK_NULL_HANDLE)
                    vkDestroyFence(上下文.设备, 项, nullptr);

            //交换链与渲染通道
            交换链_销毁(上下文);
            if (上下文.渲染通道 != VK_NULL_HANDLE)
                vkDestroyRenderPass(上下文.设备, 上下文.渲染通道, nullptr);

            //截图缓冲
            if (上下文.截图缓冲 != VK_NULL_HANDLE)
            {
                if (上下文.截图映射 != nullptr)
                    vkUnmapMemory(上下文.设备, 上下文.截图内存);
                vkDestroyBuffer(上下文.设备, 上下文.截图缓冲, nullptr);
                vkFreeMemory(上下文.设备, 上下文.截图内存, nullptr);
                上下文.截图缓冲 = VK_NULL_HANDLE;
                上下文.截图内存 = VK_NULL_HANDLE;
                上下文.截图映射 = nullptr;
            }

            //命令池
            if (上下文.命令池 != VK_NULL_HANDLE)
                vkDestroyCommandPool(上下文.设备, 上下文.命令池, nullptr);

            //设备 / 表面 / 实例
            if (上下文.设备 != VK_NULL_HANDLE)
                vkDestroyDevice(上下文.设备, nullptr);
            if (上下文.表面 != VK_NULL_HANDLE)
                vkDestroySurfaceKHR(上下文.实例, 上下文.表面, nullptr);
            if (上下文.实例 != VK_NULL_HANDLE)
                vkDestroyInstance(上下文.实例, nullptr);
        }
    }

    //运行图形操作界面
    bool 图形操作界面_运行(Test_Selection_Model& 模型, std::vector<运行包> 包表,
        bool 详细, const 截图选项* 截图)
    {
        //截图模式：隐藏窗口，按指定帧数渲染后回读图像
        const bool 截图模式 = (截图 != nullptr && !截图->路径.empty());
        //—— 窗口与 Vulkan ——
        if (!SDL_Init(SDL_INIT_VIDEO))
        {
            std::fprintf(stderr, "图形界面：SDL_Init 失败：%s\n", SDL_GetError());
            return false;
        }

        图形上下文 上下文;
        //初始窗口按主显示器可用区域收缩，避免小屏默认尺寸越界
        int 初始宽 = 截图模式 ? static_cast<int>(截图->宽) : static_cast<int>(窗口宽度);
        int 初始高 = 截图模式 ? static_cast<int>(截图->高) : static_cast<int>(窗口高度);
        if (!截图模式)
        {
            const SDL_DisplayMode* 桌面模式 = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
            if (桌面模式 != nullptr && 桌面模式->w > 0 && 桌面模式->h > 0)
            {
                初始宽 = (std::min)(初始宽, static_cast<int>(桌面模式->w * 0.9f));
                初始高 = (std::min)(初始高, static_cast<int>(桌面模式->h * 0.9f));
            }
        }
        SDL_WindowFlags 窗口标志 = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE;
        if (截图模式)
            窗口标志 |= SDL_WINDOW_HIDDEN;
        上下文.窗口 = SDL_CreateWindow(窗口标题, 初始宽, 初始高, 窗口标志);
        if (上下文.窗口 == nullptr)
        {
            std::fprintf(stderr, "图形界面：SDL_CreateWindow 失败：%s\n", SDL_GetError());
            SDL_Quit();
            return false;
        }

        //初始化失败逐级回退
        if (!实例_创建(上下文))
        {
            SDL_DestroyWindow(上下文.窗口);
            SDL_Quit();
            return false;
        }
        if (!SDL_Vulkan_CreateSurface(上下文.窗口, 上下文.实例, nullptr, &上下文.表面))
        {
            std::fprintf(stderr, "图形界面：SDL_Vulkan_CreateSurface 失败：%s\n", SDL_GetError());
            图形资源_释放(上下文);
            SDL_DestroyWindow(上下文.窗口);
            SDL_Quit();
            return false;
        }
        if (!物理设备_选择(上下文) || !设备_创建(上下文) ||
            !交换链_创建(上下文) || !命令与同步_创建(上下文))
        {
            图形资源_释放(上下文);
            SDL_DestroyWindow(上下文.窗口);
            SDL_Quit();
            return false;
        }

        //截图模式：创建回读缓冲
        if (截图模式 && !截图缓冲_创建(上下文,
            上下文.交换链.范围.width, 上下文.交换链.范围.height))
        {
            图形资源_释放(上下文);
            SDL_DestroyWindow(上下文.窗口);
            SDL_Quit();
            return false;
        }

        //—— Dear ImGui ——
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        //不写 imgui.ini
        io.IniFilename = nullptr;

        应用蓝色主题();
        if (!加载中文字体(字体像素大小))
            std::printf("[图形界面] 警告：未找到中文字体，界面中文可能无法显示。\n");

        //平台后端
        if (!ImGui_ImplSDL3_InitForVulkan(上下文.窗口))
        {
            ImGui::DestroyContext();
            图形资源_释放(上下文);
            SDL_DestroyWindow(上下文.窗口);
            SDL_Quit();
            return false;
        }

        //Vulkan 后端：使用传统渲染通道（非动态渲染）
        ImGui_ImplVulkan_InitInfo 后端信息{};
        后端信息.ApiVersion = VK_API_VERSION_1_1;
        后端信息.Instance = 上下文.实例;
        后端信息.PhysicalDevice = 上下文.物理设备;
        后端信息.Device = 上下文.设备;
        后端信息.QueueFamily = 上下文.图形队列族;
        后端信息.Queue = 上下文.图形队列;
        后端信息.DescriptorPoolSize = 描述符池规模;
        后端信息.MinImageCount = static_cast<uint32_t>(上下文.交换链.图像.size());
        后端信息.ImageCount = static_cast<uint32_t>(上下文.交换链.图像.size());
        后端信息.UseDynamicRendering = false;
        后端信息.PipelineInfoMain.RenderPass = 上下文.渲染通道;
        后端信息.PipelineInfoMain.Subpass = 0;
        后端信息.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        if (!ImGui_ImplVulkan_Init(&后端信息))
        {
            ImGui_ImplSDL3_Shutdown();
            ImGui::DestroyContext();
            图形资源_释放(上下文);
            SDL_DestroyWindow(上下文.窗口);
            SDL_Quit();
            return false;
        }

        //—— 测试运行器（进程编排，后台线程执行以保持界面可交互） ——
        Test_Runner 运行器;
        运行器.packages_set(std::move(包表), 详细);
        运行器.ui_install();

        bool 退出请求 = false;
        std::thread 执行线程;
        bool 窗口运行 = true;
        //截图帧计数与结果
        uint32_t 已渲染帧 = 0;
        bool 截图成功 = true;
        const uint32_t 截图目标帧 = 截图模式 ? (std::max)(截图->帧数, 1u) : 0;

        while (窗口运行)
        {
            //事件泵
            SDL_Event 事件;
            while (SDL_PollEvent(&事件))
            {
                if (事件.type == SDL_EVENT_QUIT ||
                    (事件.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                     事件.window.windowID == SDL_GetWindowID(上下文.窗口)))
                {
                    窗口运行 = false;
                    break;
                }
                //窗口尺寸变化：标记待重建
                if (事件.type == SDL_EVENT_WINDOW_RESIZED)
                    上下文.需重建 = true;
                ImGui_ImplSDL3_ProcessEvent(&事件);
            }
            if (!窗口运行)
                break;

            //运行器后台执行：请求运行后拉起线程，跑完回收
            if (运行器.is_running() && !执行线程.joinable())
            {
                执行线程 = std::thread([&运行器]()
                {
                    运行器.poll_on_caller();
                    //整轮无失败时刷新源码追踪基线
                    if (运行器.last_exit_code() == 0)
                        源码追踪_基线更新(运行器.green_packages_snapshot());
                });
            }
            if (!运行器.is_running() && 执行线程.joinable())
                执行线程.join();

            //窗口尺寸变化后重建交换链
            if (上下文.需重建)
            {
                上下文.需重建 = false;
                交换链_销毁(上下文);
                if (!交换链_创建(上下文))
                {
                    窗口运行 = false;
                    break;
                }
                //截图模式：交换链尺寸可能变化，重建回读缓冲
                if (截图模式)
                {
                    if (上下文.截图映射 != nullptr)
                        vkUnmapMemory(上下文.设备, 上下文.截图内存);
                    if (上下文.截图缓冲 != VK_NULL_HANDLE)
                        vkDestroyBuffer(上下文.设备, 上下文.截图缓冲, nullptr);
                    if (上下文.截图内存 != VK_NULL_HANDLE)
                        vkFreeMemory(上下文.设备, 上下文.截图内存, nullptr);
                    上下文.截图缓冲 = VK_NULL_HANDLE;
                    上下文.截图内存 = VK_NULL_HANDLE;
                    上下文.截图映射 = nullptr;
                    if (!截图缓冲_创建(上下文,
                        上下文.交换链.范围.width, 上下文.交换链.范围.height))
                    {
                        截图成功 = false;
                        窗口运行 = false;
                        break;
                    }
                }
            }

            //等待本帧栅栏
            vkWaitForFences(上下文.设备, 1, &上下文.帧栅栏[上下文.帧序号], VK_TRUE, UINT64_MAX);

            //取下一张交换链图像
            uint32_t 图像序号 = 0;
            const VkResult 取得 = vkAcquireNextImageKHR(上下文.设备, 上下文.交换链.交换链,
                UINT64_MAX, 上下文.图像可用[上下文.帧序号], VK_NULL_HANDLE, &图像序号);
            if (取得 == VK_ERROR_OUT_OF_DATE_KHR || 取得 == VK_SUBOPTIMAL_KHR)
            {
                上下文.需重建 = true;
                continue;
            }
            if (取得 != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：vkAcquireNextImageKHR 失败\n");
                窗口运行 = false;
                break;
            }

            vkResetFences(上下文.设备, 1, &上下文.帧栅栏[上下文.帧序号]);
            vkResetCommandBuffer(上下文.命令缓冲[上下文.帧序号], 0);

            //记录命令
            VkCommandBuffer 命令 = 上下文.命令缓冲[上下文.帧序号];
            VkCommandBufferBeginInfo 开始{};
            开始.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            vkBeginCommandBuffer(命令, &开始);

            VkClearValue 清屏{};
            清屏.color.float32[0] = 0.035f;
            清屏.color.float32[1] = 0.050f;
            清屏.color.float32[2] = 0.105f;
            清屏.color.float32[3] = 1.0f;

            VkRenderPassBeginInfo 通道开始{};
            通道开始.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
            通道开始.renderPass = 上下文.渲染通道;
            通道开始.framebuffer = 上下文.交换链.帧缓冲[图像序号];
            通道开始.renderArea.extent = 上下文.交换链.范围;
            通道开始.clearValueCount = 1;
            通道开始.pClearValues = &清屏;
            vkCmdBeginRenderPass(命令, &通道开始, VK_SUBPASS_CONTENTS_INLINE);

            //ImGui 帧
            ImGui_ImplSDL3_NewFrame();
            ImGui_ImplVulkan_NewFrame();
            ImGui::NewFrame();

            绘制蓝色渐变背景();
            const ImGuiViewport* 视口 = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(视口->WorkPos);
            ImGui::SetNextWindowSize(视口->WorkSize);
            ImGui::Begin("##测试操作界面", nullptr,
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            //绘制测试操作界面（选择树 / 控制 / 结果 / 输出镜像 / 轮次）
            测试界面_绘制(运行器, 模型, 退出请求, nullptr);

            ImGui::End();

            ImGui::Render();
            ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), 命令);

            vkCmdEndRenderPass(命令);

            //截图帧：把交换链图像回读到主机缓冲
            const bool 本帧截图 = 截图模式 && (已渲染帧 + 1 >= 截图目标帧);
            if (本帧截图)
            {
                VkImageMemoryBarrier 屏障{};
                屏障.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                屏障.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                屏障.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                屏障.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                屏障.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                屏障.image = 上下文.交换链.图像[图像序号];
                屏障.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                屏障.subresourceRange.levelCount = 1;
                屏障.subresourceRange.layerCount = 1;
                屏障.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                屏障.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                vkCmdPipelineBarrier(命令,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                    0, nullptr, 0, nullptr, 1, &屏障);

                VkBufferImageCopy 区域{};
                区域.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                区域.imageSubresource.layerCount = 1;
                区域.imageExtent = { 上下文.交换链.范围.width, 上下文.交换链.范围.height, 1 };
                vkCmdCopyImageToBuffer(命令, 上下文.交换链.图像[图像序号],
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 上下文.截图缓冲, 1, &区域);

                //回到呈现布局，保证后续呈现合法
                屏障.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                屏障.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                屏障.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                屏障.dstAccessMask = 0;
                vkCmdPipelineBarrier(命令,
                    VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
                    0, nullptr, 0, nullptr, 1, &屏障);
            }

            vkEndCommandBuffer(命令);

            //提交
            VkPipelineStageFlags 等待阶段 = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            VkSubmitInfo 提交{};
            提交.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            提交.waitSemaphoreCount = 1;
            提交.pWaitSemaphores = &上下文.图像可用[上下文.帧序号];
            提交.pWaitDstStageMask = &等待阶段;
            提交.commandBufferCount = 1;
            提交.pCommandBuffers = &命令;
            提交.signalSemaphoreCount = 1;
            提交.pSignalSemaphores = &上下文.渲染完成[图像序号];
            if (vkQueueSubmit(上下文.图形队列, 1, &提交, 上下文.帧栅栏[上下文.帧序号]) != VK_SUCCESS)
            {
                std::fprintf(stderr, "图形界面：vkQueueSubmit 失败\n");
                窗口运行 = false;
                break;
            }

            //呈现
            VkPresentInfoKHR 呈现{};
            呈现.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            呈现.waitSemaphoreCount = 1;
            呈现.pWaitSemaphores = &上下文.渲染完成[图像序号];
            呈现.swapchainCount = 1;
            呈现.pSwapchains = &上下文.交换链.交换链;
            呈现.pImageIndices = &图像序号;
            const VkResult 呈现结果 = vkQueuePresentKHR(上下文.呈现队列, &呈现);
            if (呈现结果 == VK_ERROR_OUT_OF_DATE_KHR || 呈现结果 == VK_SUBOPTIMAL_KHR)
                上下文.需重建 = true;

            //截图帧：等渲染完成后保存 PNG
            if (本帧截图)
            {
                vkWaitForFences(上下文.设备, 1, &上下文.帧栅栏[上下文.帧序号],
                    VK_TRUE, UINT64_MAX);
                std::string 截图错误;
                if (图像_保存PNG(截图->路径, 上下文.交换链.范围.width,
                    上下文.交换链.范围.height, 上下文.截图映射, 截图错误))
                {
                    std::printf("截图已保存：%s\n", 编码_路径到utf8(截图->路径).c_str());
                }
                else
                {
                    std::fprintf(stderr, "图形界面：截图保存失败：%s\n", 截图错误.c_str());
                    截图成功 = false;
                }
                窗口运行 = false;
            }

            //推进帧序号
            上下文.帧序号 = (上下文.帧序号 + 1) % 在途帧数;
            ++已渲染帧;

            //界面请求退出
            if (退出请求)
                窗口运行 = false;
        }

        //收尾：等测试包跑完，再拆 ImGui / 图形
        运行器.request_stop();
        if (执行线程.joinable())
            执行线程.join();
        运行器.shutdown();

        vkDeviceWaitIdle(上下文.设备);
        ImGui_ImplVulkan_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        图形资源_释放(上下文);
        SDL_DestroyWindow(上下文.窗口);
        SDL_Quit();
        return 截图成功;
    }
}
