//测试运行记录 —— 声明（数据结构，供选择模型、运行器与界面共享）
#pragma once

#include <cstdint>
#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //用例状态
    enum class Case_Status
    {
        Passed = 0,   //通过
        Failed = 1,   //失败
        Skipped = 2   //跳过
    };

    //单用例运行结果
    struct Case_Result
    {
        //所属套件名
        std::string suite{};
        //用例名
        std::string name{};
        //运行状态
        Case_Status status = Case_Status::Passed;
        //耗时（毫秒）
        int64_t elapsed_ms = 0;
        //失败消息（逐条摘要）
        std::vector<std::string> failures{};
        //是否为重试后通过的不稳定用例
        bool 不稳定 = false;
    };

    //单轮测试汇总
    struct Round_Summary
    {
        //轮次号（从 1 开始）
        uint64_t round = 0;
        //用例总数
        uint64_t total = 0;
        //通过数
        uint64_t passed = 0;
        //失败数
        uint64_t failed = 0;
        //跳过数
        uint64_t skipped = 0;
        //不稳定用例数（首轮失败、重试通过）
        uint64_t 不稳定数 = 0;
        //总耗时（毫秒）
        int64_t elapsed_ms = 0;
    };

    //输出行（供界面按级别着色）
    struct Output_Line
    {
        //输出文本
        std::string text{};
        //级别（0 分隔/标题 1 运行 2 通过 3 失败 4 跳过 5 信息）
        int level = 0;
    };
}
