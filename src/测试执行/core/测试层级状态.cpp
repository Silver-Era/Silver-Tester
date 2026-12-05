//测试层级状态 —— 实现（按测试包判定层级可用状态）
#include "测试层级状态.h"

#include "编码.h"

#include <windows.h>

#include <filesystem>
#include <utility>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //本次可用的测试包标识
        std::vector<std::string> 可用包集;
    }

    //层级显示名
    const char* test_layer_name(Test_Layer layer)
    {
        //按枚举返回中文名
        switch (layer)
        {
        case Test_Layer::Self:
            return "自测";
        case Test_Layer::Foundation:
            return "EngineFoundation";
        case Test_Layer::System:
            return "EngineSystem";
        case Test_Layer::Renderer:
            return "EngineRenderer";
        default:
            return "未识别";
        }
    }

    //层级对应的测试包标识
    const char* test_layer_package_id(Test_Layer layer)
    {
        //按枚举返回包标识
        switch (layer)
        {
        case Test_Layer::Foundation:
            return "Foundation";
        case Test_Layer::System:
            return "System";
        case Test_Layer::Renderer:
            return "Renderer";
        default:
            return "";
        }
    }

    //登记本次可用的测试包标识
    void 层级_测试包设置(const std::vector<std::string>& 可用包标识)
    {
        可用包集 = 可用包标识;
    }

    //判定各层级状态
    std::vector<Layer_Version_State> layer_version_states_get(void)
    {
        //层级与包标识的对应关系
        const struct
        {
            Test_Layer 层级;
            const char* 包标识;
        } 对照表[] =
        {
            { Test_Layer::Foundation, "Foundation" },
            { Test_Layer::System, "System" },
            { Test_Layer::Renderer, "Renderer" }
        };

        std::vector<Layer_Version_State> 结果;
        for (const auto& 项 : 对照表)
        {
            Layer_Version_State 状态;
            状态.layer = 项.层级;

            //查找该层级对应的包
            bool 找到 = false;
            for (const auto& 标识 : 可用包集)
            {
                if (标识 == 项.包标识)
                {
                    找到 = true;
                    break;
                }
            }

            //包缺失即视为不可用
            if (!找到)
            {
                状态.outdated = true;
                状态.record_missing = true;
                状态.reasons.push_back(std::string("未发现测试包：") + 项.包标识);
            }
            结果.push_back(std::move(状态));
        }
        return 结果;
    }

    //当前配置名
    const char* current_config_name(void)
    {
#ifdef NDEBUG
        return "Release";
#else
        return "Debug";
#endif
    }

    //本可执行文件所在目录
    std::string project_root_path(void)
    {
        wchar_t 缓冲[MAX_PATH] = {};
        const DWORD 长度 = ::GetModuleFileNameW(nullptr, 缓冲, MAX_PATH);
        //取不到时退回当前目录
        if (长度 == 0)
            return 编码_路径到utf8(std::filesystem::current_path());
        return 编码_路径到utf8(
            std::filesystem::path(std::wstring(缓冲, 长度)).parent_path());
    }
}
