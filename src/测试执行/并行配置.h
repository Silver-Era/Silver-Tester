//并行配置 —— 声明（全局/单包并行设置与分片计划的纯数据结构）
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>


//银测命名空间
namespace 银测
{
    //单包并行覆盖（清单或用户配置中的 parallel 字段；字段为空表示未设置）
    struct 并行覆盖
    {
        //包内分片进程数
        std::optional<int> jobs;
        //拆分方式：none / suite / case / explicit
        std::optional<std::string> split;
        //是否按历史套件耗时做加权均衡
        std::optional<bool> weighted;
        //参与分片的套件白名单（精确名或 前缀*）
        std::optional<std::vector<std::string>> include;
        //排除的套件（精确名或 前缀*）
        std::optional<std::vector<std::string>> exclude;
        //显卡包是否允许包内分片
        std::optional<bool> allow_gpu_shards;
        //显式分组：每组是一个 gtest 过滤片段的组合
        std::optional<std::vector<std::vector<std::string>>> groups;
        //慢层套件清单（精确名或 前缀*）
        std::optional<std::vector<std::string>> slow_suites;
        //默认分层：all / fast / slow
        std::optional<std::string> tier;
    };

    //全局并行配置
    struct 并行全局
    {
        //同时执行的测试包数（非显卡包）
        int package_jobs = 4;
        //全局同时运行的测试进程上限
        int max_processes = 8;
        //显卡包是否独占执行（不与其它包并发）
        bool gpu_package_serial = true;
        //所有包的默认并行设置
        并行覆盖 defaults;
        //按包标识的用户覆盖
        std::unordered_map<std::string, 并行覆盖> 包覆盖;
    };

    //合并后的单包生效配置
    struct 并行配置
    {
        //包内分片进程数
        int jobs = 1;
        //拆分方式
        std::string split = "none";
        //是否加权
        bool weighted = false;
        //包含套件
        std::vector<std::string> include;
        //排除套件
        std::vector<std::string> exclude;
        //显卡包是否允许分片
        bool allow_gpu_shards = false;
        //显式分组
        std::vector<std::vector<std::string>> groups;
        //慢层套件清单
        std::vector<std::string> slow_suites;
        //分层：all / fast / slow
        std::string tier = "all";
    };

    //单个分片
    struct 分片
    {
        //该分片使用的 gtest 过滤串
        std::string 过滤串;
        //覆盖的套件（用于展示与校验）
        std::vector<std::string> 套件;
        //用例全名（用例拆分/显式分组时填写）
        std::vector<std::string> 用例全名;
        //估算用例数
        int 用例数 = 0;
        //估算耗时（秒）
        double 估算秒 = 0.0;
    };

    //分片计划
    struct 分片计划
    {
        //分片表（非空）
        std::vector<分片> 分片表;
        //计划说明（界面/预演展示）
        std::string 说明;
    };

    //命令行并行覆盖
    struct 并行命令行
    {
        //是否提供了任一命令行并行选项
        bool 有覆盖 = false;
        //测试包并发覆盖
        std::optional<int> package_jobs;
        //单包覆盖
        并行覆盖 覆盖;
    };
}
