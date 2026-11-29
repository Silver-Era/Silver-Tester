//测试运行器 —— 实现（进程编排，对外保持旧测试层运行器接口）
#include "测试运行器.h"

#include "进程执行.h"
#include "测试报告.h"
#include "运行记录.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <unordered_set>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //输出行缓冲上限
        const int 输出上限 = 2000;
        //用例结果缓冲上限
        const int 结果上限 = 10000;

        //取文本末尾若干字符（用于错误提示附带输出）
        std::string 尾部_截取(const std::string& 文本, size_t 上限)
        {
            //长度未超限直接返回
            if (文本.size() <= 上限)
                return 文本;
            return 文本.substr(文本.size() - 上限);
        }

        //按「用例全名清单 + 包内套件表」生成该包的过滤串
        //整套件全选压缩为「套件.*」，其余逐条列出
        std::string 包过滤串_生成(const std::vector<std::string>& 用例清单,
            const std::vector<套件清单项>& 套件表)
        {
            //按套件聚合已选用例
            std::unordered_map<std::string, std::unordered_set<std::string>> 已选;
            for (const auto& 全名 : 用例清单)
            {
                const std::size_t 点 = 全名.find('.');
                //无分隔点的条目无法归套件，跳过
                if (点 == std::string::npos)
                    continue;
                已选[全名.substr(0, 点)].insert(全名.substr(点 + 1));
            }

            //按包内套件顺序拼接，保证过滤串稳定
            std::vector<std::string> 片段;
            for (const auto& 套件 : 套件表)
            {
                const auto 迭代 = 已选.find(套件.名称);
                //本包未选中该套件
                if (迭代 == 已选.end())
                    continue;

                //整套件全选：压缩
                if (迭代->second.size() >= 套件.用例.size())
                {
                    片段.push_back(套件.名称 + ".*");
                    continue;
                }

                //部分勾选：按套件内顺序逐条列出
                for (const auto& 用例名 : 套件.用例)
                {
                    if (迭代->second.count(用例名) != 0)
                        片段.push_back(套件.名称 + "." + 用例名);
                }
            }

            //用 ':' 连接
            std::string 过滤串;
            for (std::size_t i = 0; i < 片段.size(); ++i)
            {
                if (i != 0)
                    过滤串 += ":";
                过滤串 += 片段[i];
            }
            return 过滤串;
        }

        //把失败信息按行拆成逐条
        std::vector<std::string> 失败信息_拆分(const std::string& 文本)
        {
            std::vector<std::string> 结果;
            std::istringstream 流(文本);
            std::string 行;
            while (std::getline(流, 行))
            {
                //去掉行尾回车
                if (!行.empty() && 行.back() == '\r')
                    行.pop_back();
                结果.push_back(行);
            }
            return 结果;
        }
    }

    //列出一个测试包的套件与用例
    bool 运行_列举(const 测试包& 包, std::vector<套件清单项>& 输出, std::string& 错误)
    {
        //包自带参数 + 列举开关
        std::vector<std::string> 参数 = 包.附加参数;
        参数.push_back("--gtest_list_tests");

        执行结果 执行;
        if (!进程_执行(包.可执行文件, 参数, 包.工作目录, 包.超时毫秒, 执行, 错误))
            return false;

        //退出码非零即视为列举失败
        if (执行.退出码 != 0)
        {
            错误 = "列举失败（退出码 " + std::to_string(执行.退出码) + "）：" +
                尾部_截取(执行.标准错误.empty() ? 执行.标准输出 : 执行.标准错误, 2000);
            return false;
        }
        return 清单_解析(执行.标准输出, 输出, 错误);
    }

    //执行一个测试包
    bool 运行_执行(const 测试包& 包, const std::string& 过滤串,
                   std::vector<用例结果>& 输出, 包汇总& 汇总, std::string& 错误,
                   const 用例回调& 用例通知, const 总数回调& 总数通知,
                   const std::atomic<bool>* 停止标志)
    {
        输出.clear();
        汇总 = 包汇总{};

        //包自带参数 + 过滤 + 关闭颜色
        std::vector<std::string> 参数 = 包.附加参数;
        if (!过滤串.empty())
            参数.push_back("--gtest_filter=" + 过滤串);
        参数.push_back("--gtest_color=no");

        //流式解析器：边读边产出
        流式控制台解析器 解析器;
        auto 行处理 = [&](const std::string& 行, bool 错误流)
        {
            //stderr 不参与用例解析
            if (错误流)
                return;

            const int 旧总数 = 解析器.总数获取();
            解析器.行喂入(行);
            const int 新总数 = 解析器.总数获取();
            //首次解析到总数时通知
            if (新总数 > 0 && 新总数 != 旧总数 && 总数通知)
                总数通知(新总数);

            //立即交付已完成用例
            std::vector<用例结果> 新增 = 解析器.结果取出();
            for (const 用例结果& 单项 : 新增)
            {
                输出.push_back(单项);
                if (用例通知)
                    用例通知(单项);
            }
        };

        //计时
        const auto 开始 = std::chrono::steady_clock::now();
        执行结果 执行;
        const bool 启动成功 = 进程_执行(包.可执行文件, 参数, 包.工作目录, 包.超时毫秒,
            执行, 错误, 行处理, 停止标志);

        //收尾：未闭合用例按失败处理（正常结束 / 超时 / 停止都执行）
        解析器.收尾();
        {
            std::vector<用例结果> 剩余 = 解析器.结果取出();
            for (const 用例结果& 单项 : 剩余)
            {
                输出.push_back(单项);
                if (用例通知)
                    用例通知(单项);
            }
        }

        const auto 结束 = std::chrono::steady_clock::now();
        汇总.秒 = std::chrono::duration<double>(结束 - 开始).count();

        //启动失败直接返回
        if (!启动成功)
            return false;

        //流式解析不到结果时退回整段解析（极少数输出格式异常）
        if (输出.empty() && !执行.已停止)
        {
            std::vector<用例结果> 兜底;
            std::string 解析错误;
            if (控制台_解析(执行.标准输出, 兜底, 解析错误))
            {
                for (const 用例结果& 单项 : 兜底)
                {
                    输出.push_back(单项);
                    if (用例通知)
                        用例通知(单项);
                }
            }
        }

        //统计各类计数与套件数
        std::unordered_set<std::string> 套件集;
        for (const auto& 结果 : 输出)
        {
            套件集.insert(结果.套件);
            //按状态累加
            if (结果.状态 == 用例状态::通过)
                ++汇总.通过数;
            else if (结果.状态 == 用例状态::失败)
                ++汇总.失败数;
            else
                ++汇总.跳过数;
        }
        汇总.用例数 = static_cast<int>(输出.size());
        汇总.套件数 = static_cast<int>(套件集.size());

        //被停止：保留已产出的部分结果，不按错误处理
        if (执行.已停止)
            return true;

        //超时：附上已捕获输出的末段
        if (执行.超时)
        {
            错误 = "测试包运行超时（" + std::to_string(包.超时毫秒) + " ms）\n" +
                尾部_截取(执行.标准输出, 2000);
            return false;
        }

        //没有任何结果
        if (输出.empty())
        {
            错误 = "未从测试包输出中解析到任何用例结果（退出码 "
                + std::to_string(执行.退出码) + "）";
            if (!执行.标准错误.empty())
                错误 += "\n" + 尾部_截取(执行.标准错误, 2000);
            return false;
        }

        //非零退出但没有任何失败，说明测试包异常退出（崩溃 / 参数错误）
        if (执行.退出码 != 0 && 汇总.失败数 == 0)
        {
            错误 = "测试包异常退出（退出码 " + std::to_string(执行.退出码) + "）\n" +
                尾部_截取(执行.标准错误.empty() ? 执行.标准输出 : 执行.标准错误, 2000);
            return false;
        }
        return true;
    }

    //========================================================================
    // Test_Runner
    //========================================================================
    Test_Runner::~Test_Runner(void)
    {
        shutdown();
    }

    void Test_Runner::packages_set(std::vector<运行包> 包表, bool 详细)
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        packages_ = std::move(包表);
        detailed_ = 详细;
    }

    void Test_Runner::ui_install(void)
    {
        //进程模型没有进程内 gtest 监听器，保留空实现以兼容旧接口
    }

    bool Test_Runner::request_run(const std::vector<std::string>& cases)
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        //空清单且无过滤串：拒绝
        if (cases.empty() && filter_override_.empty())
            return false;
        pending_ = cases;
        queued_ = true;
        stop_requested_ = false;
        停止标志_ = false;
        running_ = true;
        return true;
    }

    void Test_Runner::filter_set(const std::string& 过滤串)
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        filter_override_ = 过滤串;
    }

    void Test_Runner::request_stop(void)
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        stop_requested_ = true;
        停止标志_ = true;
    }

    void Test_Runner::retry_set(int 次数)
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        重试次数_ = (std::max)(次数, 0);
    }

    int Test_Runner::retry_get(void) const
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        return 重试次数_;
    }

    void Test_Runner::clear_results(void)
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        cases_.clear();
        rounds_.clear();
        output_.clear();
        errors_.clear();
        completed_ = 0;
        total_ = 0;
        exit_code_ = 0;
        elapsed_ms_ = 0;
    }

    void Test_Runner::shutdown(void)
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        queued_ = false;
        running_ = false;
        stop_requested_ = true;
        停止标志_ = true;
        pending_.clear();
    }

    void Test_Runner::poll_on_caller(void)
    {
        //取出排队任务
        std::vector<std::string> 用例清单;
        std::string 过滤串;
        {
            std::lock_guard<std::mutex> 锁(mtx_);
            //无排队任务立即返回
            if (!queued_)
                return;
            用例清单 = pending_;
            过滤串 = filter_override_;
            pending_.clear();
            queued_ = false;
        }

        //执行一整轮
        round_run(用例清单, 过滤串);

        std::lock_guard<std::mutex> 锁(mtx_);
        running_ = false;
    }

    bool Test_Runner::is_running(void) const
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        return running_;
    }

    int Test_Runner::last_exit_code(void) const
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        return exit_code_;
    }

    void Test_Runner::progress_get(int& completed_out, int& total_out) const
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        completed_out = completed_;
        total_out = total_;
    }

    void Test_Runner::rounds_snapshot(std::vector<Round_Summary>& rounds_out) const
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        rounds_out = rounds_;
    }

    void Test_Runner::cases_snapshot(std::vector<Case_Result>& cases_out, int max_count) const
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        cases_out.clear();
        //只拷贝末尾 max_count 条
        const std::size_t 起始 = cases_.size() > static_cast<std::size_t>(max_count)
            ? cases_.size() - static_cast<std::size_t>(max_count) : 0;
        for (std::size_t i = 起始; i < cases_.size(); ++i)
            cases_out.push_back(cases_[i]);
    }

    void Test_Runner::output_tail(std::vector<Output_Line>& lines_out, int max_count) const
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        lines_out.clear();
        //只拷贝末尾 max_count 条
        const std::size_t 起始 = output_.size() > static_cast<std::size_t>(max_count)
            ? output_.size() - static_cast<std::size_t>(max_count) : 0;
        for (std::size_t i = 起始; i < output_.size(); ++i)
            lines_out.push_back(output_[i]);
    }

    std::vector<std::string> Test_Runner::errors_snapshot(void) const
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        return errors_;
    }

    std::vector<std::string> Test_Runner::green_packages_snapshot(void) const
    {
        std::lock_guard<std::mutex> 锁(mtx_);
        return green_packages_;
    }

    void Test_Runner::line_append(const std::string& text, int level)
    {
        //超出上限丢弃最旧
        if (static_cast<int>(output_.size()) >= 输出上限)
            output_.erase(output_.begin());
        output_.push_back(Output_Line{text, level});
    }

    void Test_Runner::case_store(const Case_Result& 结果)
    {
        //超出上限丢弃最旧
        if (static_cast<int>(cases_.size()) >= 结果上限)
            cases_.erase(cases_.begin());
        cases_.push_back(结果);
    }

    void Test_Runner::round_run(const std::vector<std::string>& cases, const std::string& 过滤串)
    {
        const auto 开始 = std::chrono::steady_clock::now();

        int 轮通过 = 0;
        int 轮失败 = 0;
        int 轮跳过 = 0;
        int 轮总数 = 0;
        //本轮不稳定用例数（首轮失败、重试通过）
        int 轮不稳定 = 0;
        //本轮用例（用于重试改判与落盘）
        std::vector<Case_Result> 本轮用例;
        //本轮包级错误
        std::vector<std::string> 本轮错误;
        //环境采集用的包表副本
        std::vector<测试包> 包表副本;
        {
            std::lock_guard<std::mutex> 锁(mtx_);
            包表副本.reserve(packages_.size());
            for (const auto& 运行项 : packages_)
                包表副本.push_back(运行项.包);
        }
        //过滤模式：用例清单为空，总数由 gtest 报告行累加
        const bool 过滤模式 = cases.empty() && !过滤串.empty();

        //轮首复位
        {
            std::lock_guard<std::mutex> 锁(mtx_);
            completed_ = 0;
            total_ = static_cast<int>(cases.size());
            exit_code_ = 0;
            green_packages_.clear();
        }

        //单包执行（串行与并行复用）
        auto 执行单包 = [&](const 运行包& 运行项)
        {
            //收到停止请求即跳过
            {
                std::lock_guard<std::mutex> 锁(mtx_);
                if (stop_requested_)
                    return;
            }

            //直接过滤串优先，否则按用例清单裁剪出本包的过滤串
            std::string 本地过滤 = 过滤串;
            if (本地过滤.empty())
                本地过滤 = 包过滤串_生成(cases, 运行项.套件);
            //本包无选中内容
            if (本地过滤.empty())
                return;

            //包开始行先落库，界面立即显示
            {
                std::lock_guard<std::mutex> 锁(mtx_);
                line_append("[" + 运行项.包.标识 + "] " + 运行项.包.名称, 0);
            }

            //本包统计（仅由本包的输出读取线程写入，进程结束后再读取）
            int 本包失败 = 0;
            int 本包用例数 = 0;

            //单用例实时入库
            auto 用例通知 = [&](const 用例结果& 单项)
            {
                Case_Result 结果;
                结果.suite = 单项.套件;
                结果.name = 单项.名称;
                结果.elapsed_ms = static_cast<int64_t>(单项.秒 * 1000.0);

                //状态映射
                if (单项.状态 == 用例状态::失败)
                {
                    结果.status = Case_Status::Failed;
                    ++本包失败;
                }
                else if (单项.状态 == 用例状态::跳过)
                    结果.status = Case_Status::Skipped;
                else
                    结果.status = Case_Status::Passed;
                结果.failures = 失败信息_拆分(单项.失败信息);

                std::lock_guard<std::mutex> 锁(mtx_);
                case_store(结果);
                //本轮用例留档（重试改判与运行记录使用）
                本轮用例.push_back(结果);
                ++completed_;
                ++轮总数;
                ++本包用例数;
                //总数未知时保证进度不越界
                if (total_ < completed_)
                    total_ = completed_;

                //累计计数与输出行
                if (结果.status == Case_Status::Passed)
                {
                    ++轮通过;
                    line_append("[ 通过 ] " + 结果.suite + "." + 结果.name, 2);
                }
                else if (结果.status == Case_Status::Failed)
                {
                    ++轮失败;
                    line_append("[ 失败 ] " + 结果.suite + "." + 结果.name, 3);
                    //失败明细逐行追加
                    for (const auto& 行 : 结果.failures)
                        line_append("    " + 行, 3);
                }
                else
                {
                    ++轮跳过;
                    line_append("[ 跳过 ] " + 结果.suite + "." + 结果.name, 4);
                }
            };

            //gtest 报告的总数：过滤模式下累加，选择模式下沿用预知总数
            auto 总数通知 = [&](int 数量)
            {
                //选择模式总数已在轮首确定
                if (!过滤模式)
                    return;
                std::lock_guard<std::mutex> 锁(mtx_);
                total_ += 数量;
            };

            std::vector<用例结果> 结果集;
            包汇总 汇总;
            std::string 错误;
            const bool 成功 = 运行_执行(运行项.包, 本地过滤, 结果集, 汇总, 错误,
                用例通知, 总数通知, &停止标志_);

            //包级错误：记录后继续
            if (!成功)
            {
                std::lock_guard<std::mutex> 锁(mtx_);
                errors_.push_back("[" + 运行项.包.标识 + "] " + 错误);
                本轮错误.push_back("[" + 运行项.包.标识 + "] " + 错误);
                line_append("[" + 运行项.包.标识 + "] 错误：" + 错误, 3);
                exit_code_ = 1;
                return;
            }

            //整包无失败且有用例，记为可更新基线的成功包
            if (本包用例数 > 0 && 本包失败 == 0 && !停止标志_.load())
            {
                std::lock_guard<std::mutex> 锁(mtx_);
                green_packages_.push_back(运行项.包.标识);
            }
        };

        //无显卡需求的包并发执行；需要显卡的包最后串行独占执行
        std::vector<const 运行包*> 并发包表;
        std::vector<const 运行包*> 独占包表;
        for (const auto& 运行项 : packages_)
        {
            if (运行项.包.需要显卡)
                独占包表.push_back(&运行项);
            else
                并发包表.push_back(&运行项);
        }

        //并发执行（最多 4 路，避免机器过载）
        if (!并发包表.empty())
        {
            std::atomic<std::size_t> 下一个{ 0 };
            const unsigned 硬件线程 = std::thread::hardware_concurrency();
            const int 线程数 = (std::max)(1, (std::min)(4,
                static_cast<int>(硬件线程 == 0 ? 1 : 硬件线程)));
            std::vector<std::thread> 线程表;
            线程表.reserve(static_cast<std::size_t>(线程数));
            for (int 线程序号 = 0; 线程序号 < 线程数; ++线程序号)
            {
                线程表.emplace_back([&]()
                {
                    for (;;)
                    {
                        //停止后不再领取新包
                        if (停止标志_.load())
                            return;
                        const std::size_t 序号 = 下一个.fetch_add(1);
                        //包已领完
                        if (序号 >= 并发包表.size())
                            return;
                        执行单包(*并发包表[序号]);
                    }
                });
            }
            for (std::thread& 线程 : 线程表)
                线程.join();
        }

        //独占显卡的包串行执行，避免并行争用设备
        for (const 运行包* 运行项 : 独占包表)
        {
            //停止后不再执行
            if (停止标志_.load())
                break;
            执行单包(*运行项);
        }

        //—— 失败自动重试：重试通过的用例改判为「不稳定」 ——
        int 剩余重试 = 0;
        {
            std::lock_guard<std::mutex> 锁(mtx_);
            剩余重试 = 重试次数_;
        }
        for (int 尝试 = 1; 尝试 <= 剩余重试 && 轮失败 > 0 && !停止标志_.load(); ++尝试)
        {
            //收集本轮仍未通过的失败用例全名
            std::vector<std::string> 待重试;
            for (const Case_Result& 用例 : 本轮用例)
            {
                if (用例.status == Case_Status::Failed)
                    待重试.push_back(用例.suite + "." + 用例.name);
            }
            //没有可重试用例
            if (待重试.empty())
                break;

            for (const auto& 运行项 : packages_)
            {
                //收到停止请求立即结束重试
                if (停止标志_.load())
                    break;
                const std::string 本地过滤 = 包过滤串_生成(待重试, 运行项.套件);
                //该包没有待重试用例
                if (本地过滤.empty())
                    continue;

                std::unordered_map<std::string, bool> 重试通过;
                auto 重试通知 = [&](const 用例结果& 单项)
                {
                    重试通过[单项.套件 + "." + 单项.名称] = (单项.状态 == 用例状态::通过);
                };

                std::vector<用例结果> 重试结果;
                包汇总 重试汇总;
                std::string 重试错误;
                运行_执行(运行项.包, 本地过滤, 重试结果, 重试汇总, 重试错误,
                    重试通知, nullptr, &停止标志_);

                //把重试通过的失败用例改判
                for (Case_Result& 用例 : 本轮用例)
                {
                    if (用例.status != Case_Status::Failed)
                        continue;
                    const auto 命中 = 重试通过.find(用例.suite + "." + 用例.name);
                    //重试仍失败或未执行
                    if (命中 == 重试通过.end() || !命中->second)
                        continue;
                    用例.status = Case_Status::Passed;
                    用例.不稳定 = true;
                    --轮失败;
                    ++轮通过;
                    ++轮不稳定;

                    //同步改判内存中最新一条同名列档
                    std::lock_guard<std::mutex> 锁(mtx_);
                    for (std::size_t 反序 = cases_.size(); 反序 > 0; --反序)
                    {
                        Case_Result& 存档 = cases_[反序 - 1];
                        if (存档.suite == 用例.suite && 存档.name == 用例.name &&
                            存档.status == Case_Status::Failed && !存档.不稳定)
                        {
                            存档.status = Case_Status::Passed;
                            存档.不稳定 = true;
                            break;
                        }
                    }
                    line_append("[不稳定] " + 用例.suite + "." + 用例.name, 4);
                }
            }
        }

        //轮末汇总
        const auto 结束 = std::chrono::steady_clock::now();
        const int64_t 耗时 = std::chrono::duration_cast<std::chrono::milliseconds>(结束 - 开始).count();

        Round_Summary 轮汇总;
        {
            std::lock_guard<std::mutex> 锁(mtx_);
            elapsed_ms_ = 耗时;
            //过滤串路径下用例清单为空，进度总数以实际结果为准
            if (total_ == 0)
            {
                total_ = 轮总数;
                completed_ = 轮总数;
            }
            轮汇总.round = static_cast<int>(rounds_.size()) + 1;
            轮汇总.total = 轮总数;
            轮汇总.passed = 轮通过;
            轮汇总.failed = 轮失败;
            轮汇总.skipped = 轮跳过;
            轮汇总.不稳定数 = 轮不稳定;
            轮汇总.elapsed_ms = 耗时;
            rounds_.push_back(轮汇总);

            //有失败或包级错误即判本轮失败
            if (轮失败 > 0 || !本轮错误.empty())
                exit_code_ = 1;
            //用户主动停止：使用独立退出码，避免被当作全绿
            if (停止标志_.load())
                exit_code_ = 130;
        }

        //—— 运行记录落盘（锁外执行磁盘与 git 读取） ——
        运行记录 记录;
        记录.时间 = 运行记录_当前时间();
        记录.轮号 = 轮汇总.round;
        记录.耗时毫秒 = 耗时;
        记录.汇总 = 轮汇总;
        记录.汇总.round = 轮汇总.round;
        记录.用例 = std::move(本轮用例);
        记录.包级错误 = std::move(本轮错误);
        运行记录_环境采集(包表副本, 记录.环境);

        std::filesystem::path 记录路径;
        std::string 保存错误;
        if (运行记录_保存(记录, 记录路径, 保存错误))
        {
            //导出同目录的 JUnit 与 HTML 报告
            std::filesystem::path 报告基 = 记录路径;
            报告基.replace_extension();
            std::filesystem::path junit路径 = 报告基;
            junit路径 += L"_junit.xml";
            std::filesystem::path html路径 = 报告基;
            html路径 += L"_report.html";
            std::string 导出错误;
            测试报告_写出JUnit(记录, junit路径, 导出错误);
            测试报告_写出HTML(记录, html路径, 导出错误);
        }
        else
        {
            std::lock_guard<std::mutex> 锁(mtx_);
            line_append("[记录] 保存运行记录失败：" + 保存错误, 5);
        }
    }
}
