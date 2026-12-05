//测试层级状态 —— 声明（按测试包判定层级可用状态）
#pragma once

#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //测试层级（编号与选择模型的层级分组一致）
    enum class Test_Layer : int
    {
        Self = 0,        //装载器自测（当前暂未使用）
        Foundation = 1,  //EngineFoundation 测试包
        System = 2,      //EngineSystem 测试包
        Renderer = 3,    //EngineRenderer 测试包
        Unknown = 4      //未识别来源
    };

    //参与分组判定的层级数量（不含 Unknown）
    constexpr int test_layer_count = 4;

    //层级显示名（界面分组标题）
    const char* test_layer_name(Test_Layer layer);

    //层级对应的测试包标识（无对应包时返回空串）
    const char* test_layer_package_id(Test_Layer layer);

    //单个层级的状态
    struct Layer_Version_State
    {
        //层级
        Test_Layer layer = Test_Layer::Unknown;
        //是否不可用（测试包缺失或产物缺失）
        bool outdated = false;
        //是否缺少测试包
        bool record_missing = false;
        //不可用原因（逐条，界面直接展示）
        std::vector<std::string> reasons;
    };

    //登记本次可用的测试包标识（由主程序扫描后写入）
    void 层级_测试包设置(const std::vector<std::string>& 可用包标识);

    //判定各层级状态
    std::vector<Layer_Version_State> layer_version_states_get(void);

    //当前配置名（Debug / Release）
    const char* current_config_name(void);

    //本可执行文件所在目录
    std::string project_root_path(void);
}
