//并行调度 —— 声明（配置解析/合并、分片计划、套件权重、进程配额）
#pragma once

#include "并行配置.h"
#include "结果解析.h"

#include "nlohmann/json.hpp"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //—— 配置解析与序列化 ——

    //解析单包并行覆盖（parallel 对象）
    bool 并行覆盖_解析(const nlohmann::json& 根, 并行覆盖& 输出, std::string& 错误);

    //解析全局并行配置（parallel 对象）
    bool 并行全局_解析(const nlohmann::json& 根, 并行全局& 输出, std::string& 错误);

    //序列化全局并行配置
    nlohmann::json 并行全局_序列化(const 并行全局& 全局);

    //—— 运行时状态（由主程序在启动时写入） ——

    //设置全局与命令行并行配置
    void 并行状态_设置(const 并行全局& 全局, const 并行命令行& 命令行);

    //取全局并行配置
    并行全局 并行状态_全局获取(void);

    //取命令行并行配置
    并行命令行 并行状态_命令行获取(void);

    //—— 合并 ——

    //合并单包生效配置（优先级：命令行 > 用户按包覆盖 > 清单覆盖 > 全局默认）
    //需要显卡且未允许分片时，jobs 强制为 1
    并行配置 并行配置_合并(const 并行全局& 全局, const std::string& 包标识, bool 需要显卡,
        const 并行覆盖* 清单覆盖, const 并行覆盖* 命令行覆盖);

    //—— 过滤串与分片计划 ——

    //按「用例全名清单 + 包内套件表」生成过滤串
    //整套件全选压缩为「套件.*」，其余逐条列出，':' 连接
    std::string 过滤串_由用例生成(const std::vector<std::string>& 用例清单,
        const std::vector<套件清单项>& 套件表);

    //构建单包分片计划
    //选中用例：勾选模式下的「套件.用例」全名；过滤串覆盖：--filter 原样透传（非空时默认不分片）
    //错误非空表示配置非法或本包无可用用例
    bool 分片计划_构建(const std::string& 包标识, bool 需要显卡,
        const std::vector<套件清单项>& 套件表,
        const std::vector<std::string>& 选中用例,
        const std::string& 过滤串覆盖,
        const 并行配置& 配置,
        const std::map<std::string, double>& 权重,
        分片计划& 输出, std::string& 错误);

    //—— 套件权重 ——

    //读取权重文件（不存在视为空）
    bool 权重_读取(const std::filesystem::path& 路径, std::map<std::string, double>& 输出,
        std::string& 错误);

    //把本次套件耗时与历史权重按「逐项取最小值」合并写回
    bool 权重_合并写回(const std::filesystem::path& 路径,
        const std::map<std::string, double>& 本次, std::string& 错误);

    //—— 进程配额 ——

    //全局在途测试进程配额（阻塞获取，可响应停止）
    class 进程配额
    {
    public:
        //构造：上限至少为 1
        explicit 进程配额(int 上限);
        //不可拷贝
        进程配额(const 进程配额&) = delete;
        进程配额& operator=(const 进程配额&) = delete;
        //析构：唤醒等待者
        ~进程配额(void);

        //获取一个名额；停止标志置位时返回 false
        bool 获取(const std::atomic<bool>* 停止标志 = nullptr);
        //释放名额
        void 释放(void);

    private:
        //保护计数
        std::mutex 锁_;
        //等待条件
        std::condition_variable 条件_;
        //上限
        int 上限_ = 1;
        //已用名额
        int 已用_ = 0;
    };
}
