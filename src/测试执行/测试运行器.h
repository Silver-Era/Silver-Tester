//测试运行器 —— 声明（进程编排，接口与旧测试层运行器保持一致）
#pragma once

#include "结果解析.h"
#include "测试包.h"
#include "测试运行记录.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //单个测试包的运行汇总
    struct 包汇总
    {
        //执行的套件数
        uint64_t 套件数 = 0;
        //用例总数
        uint64_t 用例数 = 0;
        //通过数
        uint64_t 通过数 = 0;
        //失败数
        uint64_t 失败数 = 0;
        //跳过数
        uint64_t 跳过数 = 0;
        //总耗时（秒）
        double 秒 = 0.0;
    };

    //运行包：测试包 + 该包的套件清单
    struct 运行包
    {
        //测试包
        测试包 包;
        //该包的套件与用例
        std::vector<套件清单项> 套件;
    };

    //列出一个测试包的套件与用例
    bool 运行_列举(const 测试包& 包, std::vector<套件清单项>& 输出, std::string& 错误);

    //单用例实时通知
    using 用例回调 = std::function<void(const 用例结果&)>;
    //总用例数通知（gtest 报告 Running N tests 时触发）
    using 总数回调 = std::function<void(uint64_t)>;

    //执行一个测试包（过滤串为空表示全跑）
    //用例通知 / 总数通知：可选，用于边跑边刷新界面
    //停止标志：可选，置位后立即终止测试进程
    bool 运行_执行(const 测试包& 包, const std::string& 过滤串,
                   std::vector<用例结果>& 输出, 包汇总& 汇总, std::string& 错误,
                   const 用例回调& 用例通知 = {},
                   const 总数回调& 总数通知 = {},
                   const std::atomic<bool>* 停止标志 = nullptr);

    //测试运行器：对外接口沿用旧测试层（request_run / poll_on_caller / 快照）
    class Test_Runner
    {
    public:
        //构造
        Test_Runner(void) = default;
        //析构（收尾）
        ~Test_Runner(void);
        //不可拷贝、不可移动
        Test_Runner(const Test_Runner&) = delete;
        Test_Runner& operator=(const Test_Runner&) = delete;

        //设置测试包表（可重复调用，覆盖旧表）
        void packages_set(std::vector<运行包> 包表, bool 详细 = false);
        //兼容旧接口：进程模型没有进程内监听器可装，保留空实现
        void ui_install(void);
        //请求运行一轮（用例全名清单；空清单且无过滤串时被拒绝）
        bool request_run(const std::vector<std::string>& cases);
        //直接指定过滤串（与 request_run 二选一，优先于用例清单）
        void filter_set(const std::string& 过滤串);
        //请求停止：跑完当前测试包后不再继续
        void request_stop(void);
        //设置失败自动重试次数（0 表示关闭；轮末对失败用例重跑）
        void retry_set(int 次数);
        //取当前失败重试次数
        int retry_get(void) const;
        //清空全部结果与输出
        void clear_results(void);
        //关闭：请求停止并复位状态
        void shutdown(void);
        //主线程轮询：有排队任务时执行一整轮并返回
        void poll_on_caller(void);

        //是否处于运行状态
        bool is_running(void) const;
        //上一轮退出码（0 表示无失败、无错误）
        int last_exit_code(void) const;

        //—— 只读快照 ——
        //取当前轮进度（完成数 / 总数）
        void progress_get(uint64_t& completed_out, uint64_t& total_out) const;
        //取当前轮各状态计数（不受结果快照上限影响）
        void counts_get(uint64_t& passed_out, uint64_t& failed_out,
            uint64_t& skipped_out) const;
        //取轮次汇总拷贝
        void rounds_snapshot(std::vector<Round_Summary>& rounds_out) const;
        //取用例结果拷贝（默认不限量）
        void cases_snapshot(std::vector<Case_Result>& cases_out,
            uint64_t max_count = UINT64_MAX) const;
        //取输出尾部拷贝（默认不限量）
        void output_tail(std::vector<Output_Line>& lines_out,
            uint64_t max_count = UINT64_MAX) const;
        //取包级错误（超时 / 崩溃 / 无法启动）
        std::vector<std::string> errors_snapshot(void) const;
        //取本轮回合中无失败、无包级错误的包标识
        std::vector<std::string> green_packages_snapshot(void) const;
        //并行配置摘要（界面状态行）
        std::string parallel_summary(void) const;

    private:
        //执行一轮
        void round_run(const std::vector<std::string>& cases, const std::string& 过滤串);
        //追加一条输出行（须已持锁）
        void line_append(const std::string& text, int level);
        //记录一条用例结果（须已持锁）
        void case_store(const Case_Result& 结果);

        //互斥锁（保护全部容器与计数）
        mutable std::mutex mtx_;
        //测试包表
        std::vector<运行包> packages_;
        //排队中的用例清单
        std::vector<std::string> pending_;
        //直接过滤串
        std::string filter_override_;
        //是否有排队任务
        bool queued_ = false;
        //是否收到停止请求
        bool stop_requested_ = false;
        //失败自动重试次数（0 表示关闭）
        int 重试次数_ = 0;
        //原子停止标志（供子进程轮询，避免长期持锁）
        std::atomic<bool> 停止标志_{ false };
        //是否打印测试包原始输出
        bool detailed_ = false;
        //是否处于运行状态
        bool running_ = false;
        //上一轮退出码
        int exit_code_ = 0;
        //当前轮进度
        uint64_t completed_ = 0;
        uint64_t total_ = 0;
        //当前轮状态计数（不受结果缓冲上限影响）
        uint64_t 通过计数_ = 0;
        uint64_t 失败计数_ = 0;
        uint64_t 跳过计数_ = 0;
        //轮次历史
        std::vector<Round_Summary> rounds_;
        //用例结果
        std::vector<Case_Result> cases_;
        //输出缓冲
        std::vector<Output_Line> output_;
        //包级错误
        std::vector<std::string> errors_;
        //本轮回合成功的包标识
        std::vector<std::string> green_packages_;
        //上一轮耗时（毫秒）
        int64_t elapsed_ms_ = 0;
    };
}
