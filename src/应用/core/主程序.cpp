//主程序 —— SilverTester 命令行入口
#include "控制台选择菜单.h"
#include "编码.h"
//运行时目录（.SilverTest）
#include "运行时目录.h"
#include "图形操作界面.h"
#include "测试包.h"
//缺失可执行文件时自动构建
#include "测试构建.h"
#include "测试层级状态.h"
#include "测试运行器.h"
#include "测试选择模型.h"
#include "源码追踪.h"
#include "用例源码索引.h"
#include "运行记录.h"
#include "测试报告.h"
#include "测试器设置.h"
//并行配置与分片计划
#include "并行配置.h"
#include "并行调度.h"
#include "退出等待判定.h"

#include "nlohmann/json.hpp"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //命令行选项
        struct 选项
        {
            //测试包清单目录
            std::filesystem::path 包目录;
            //只跑指定包（为空表示全部）
            std::vector<std::string> 包筛选;
            //列举套件与用例
            bool 列举 = false;
            //执行用例
            bool 运行 = false;
            //gtest 过滤串
            std::string 过滤串;
            //选择模式：off / console
            std::string 选择器 = "off";
            //是否显式指定了选择器
            bool 选择器已指定 = false;
            //统一结果 JSON 输出路径
            std::filesystem::path 输出json;
            //JUnit XML 输出路径（供 CI 使用）
            std::filesystem::path 输出junit;
            //运行记录根目录（覆盖配置文件设置）
            std::filesystem::path 记录目录;
            //并行命令行覆盖
            并行命令行 并行;
            //只打印分片计划，不执行
            bool 列举分片 = false;
            //超时覆盖（毫秒，<0 表示用包内配置）
            int 超时毫秒 = -1;
            //是否打印测试包原始输出
            bool 详细 = false;
            //结束后是否等待按键
            bool 等待 = false;
            //无头截图选项
            截图选项 截图;
            //是否启用无头截图
            bool 截图模式 = false;
            //原样透传给测试包的 --gtest_* 参数
            std::vector<std::string> 透传参数;
        };

        //包准备结果
        struct 包准备
        {
            //测试包
            测试包 包;
            //该包的套件
            std::vector<套件清单项> 套件;
            //列举错误（空表示可用）
            std::string 列举错误;
        };

        //打印帮助
        void 帮助_打印()
        {
            std::printf(
                "SilverTester · 测试编排平台\n"
                "\n"
                "用法：\n"
                "  SilverTester          （无参数，等同 --run 打开图形界面）\n"
                "  SilverTester --list [选项]\n"
                "  SilverTester --run  [选项]\n"
                "\n"
                "选项：\n"
                "  --here               以当前工作目录为基准（右键菜单使用）\n"
                "  --packages <目录>    测试包清单目录（缺省为当前目录/.SilverTest/packages）\n"
                "  --package <标识>     只处理指定包，可重复\n"
                "  --filter <过滤串>    gtest 过滤串，直接透传\n"
                "  --selector <模式>    off / console / window（缺省：无过滤串时 window）\n"
                "  --json <文件>        输出统一结果 JSON\n"
                "  --junit <文件>       输出 JUnit XML 报告\n"
                "  --record-dir <目录>  运行记录与自动报告的输出目录\n"
                "  --jobs <n>           包内并行分片进程数（覆盖配置）\n"
                "  --split <方式>       分片方式：none / suite / case / explicit\n"
                "  --tier <分层>        快慢分层：all / fast / slow\n"
                "  --package-jobs <n>   测试包级并发数（覆盖配置）\n"
                "  --no-parallel        本次全部单进程执行\n"
                "  --list-shards        只打印分片计划，不执行\n"
                "  --timeout <毫秒>     覆盖单包超时\n"
                "  --verbose            失败时打印测试包原始输出\n"
                "  --wait               结束后等待按键\n"
                "  --screenshot <文件>  无头截图：隐藏窗口渲染若干帧后保存 PNG\n"
                "  --screenshot-size <宽x高>  截图尺寸（缺省 1280x800）\n"
                "  --screenshot-frames <n>    截图前渲染帧数（缺省 3）\n"
                "  --help               显示本帮助\n"
                "\n"
                "运行时目录：当前工作目录/.SilverTest（需提前创建），\n"
                "其中存放 测试器配置.json、追踪基线.json、运行记录/ 与 packages/。\n"
                "测试包可执行文件缺失且清单提供 build 段时，启动阶段会自动编译。\n");
        }

        //图形模式下用消息框提示启动错误（避免右键启动时控制台一闪而过）
        void 图形模式错误提示(const std::string& 文本)
        {
            const std::wstring 宽文本 = 编码_utf8到宽(文本);
            ::MessageBoxW(nullptr, 宽文本.c_str(), L"SilverTester", MB_ICONERROR | MB_OK);
        }

        //测试包标识到层级的映射
        Test_Layer 层级_映射(const std::string& 标识)
        {
            if (标识 == "Foundation")
                return Test_Layer::Foundation;
            if (标识 == "System")
                return Test_Layer::System;
            if (标识 == "Renderer")
                return Test_Layer::Renderer;
            return Test_Layer::Unknown;
        }

        //解析命令行
        bool 选项_解析(const std::vector<std::string>& 参数, 选项& 输出, std::string& 错误)
        {
            for (std::size_t 下标 = 0; 下标 < 参数.size(); ++下标)
            {
                std::string 项 = 参数[下标];
                std::string 值;
                bool 带值 = false;

                //支持 --key=value 形式
                const std::size_t 等号 = 项.find('=');
                if (项.rfind("--", 0) == 0 && 等号 != std::string::npos)
                {
                    值 = 项.substr(等号 + 1);
                    项 = 项.substr(0, 等号);
                    带值 = true;
                }

                //需要取值的选项统一走这里
                const auto 取值 = [&](std::string& 目标) -> bool
                {
                    //已带 = 值
                    if (带值)
                    {
                        目标 = 值;
                        return true;
                    }
                    //否则吞掉下一个参数
                    if (下标 + 1 >= 参数.size())
                    {
                        错误 = "选项缺少取值：" + 项;
                        return false;
                    }
                    目标 = 参数[++下标];
                    return true;
                };

                if (项 == "--packages")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    输出.包目录 = 编码_utf8到路径(文本);
                }
                else if (项 == "--package")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    输出.包筛选.push_back(文本);
                }
                else if (项 == "--list")
                    输出.列举 = true;
                else if (项 == "--run")
                    输出.运行 = true;
                else if (项 == "--filter")
                {
                    if (!取值(输出.过滤串))
                        return false;
                }
                else if (项 == "--selector")
                {
                    if (!取值(输出.选择器))
                        return false;
                    输出.选择器已指定 = true;
                }
                else if (项 == "--json")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    输出.输出json = 编码_utf8到路径(文本);
                }
                else if (项 == "--junit")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    输出.输出junit = 编码_utf8到路径(文本);
                }
                else if (项 == "--record-dir")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    输出.记录目录 = 编码_utf8到路径(文本);
                }
                else if (项 == "--jobs")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    const int 数量 = std::atoi(文本.c_str());
                    //分片数必须为正
                    if (数量 < 1)
                    {
                        错误 = "--jobs 必须大于 0";
                        return false;
                    }
                    输出.并行.覆盖.jobs = 数量;
                    输出.并行.有覆盖 = true;
                }
                else if (项 == "--split")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    //仅接受四种拆分方式
                    if (文本 != "none" && 文本 != "suite" && 文本 != "case" &&
                        文本 != "explicit")
                    {
                        错误 = "--split 只能是 none / suite / case / explicit";
                        return false;
                    }
                    输出.并行.覆盖.split = 文本;
                    输出.并行.有覆盖 = true;
                }
                else if (项 == "--tier")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    //仅接受三种分层
                    if (文本 != "all" && 文本 != "fast" && 文本 != "slow")
                    {
                        错误 = "--tier 只能是 all / fast / slow";
                        return false;
                    }
                    输出.并行.覆盖.tier = 文本;
                    输出.并行.有覆盖 = true;
                }
                else if (项 == "--package-jobs")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    const int 数量 = std::atoi(文本.c_str());
                    //包并发数必须为正
                    if (数量 < 1)
                    {
                        错误 = "--package-jobs 必须大于 0";
                        return false;
                    }
                    输出.并行.package_jobs = 数量;
                    输出.并行.有覆盖 = true;
                }
                else if (项 == "--no-parallel")
                {
                    输出.并行.覆盖.jobs = 1;
                    输出.并行.覆盖.split = std::string("none");
                    输出.并行.有覆盖 = true;
                }
                else if (项 == "--list-shards")
                    输出.列举分片 = true;
                else if (项 == "--timeout")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    输出.超时毫秒 = std::atoi(文本.c_str());
                }
                else if (项 == "--verbose")
                    输出.详细 = true;
                else if (项 == "--wait")
                    输出.等待 = true;
                else if (项 == "--screenshot")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    输出.截图.路径 = 编码_utf8到路径(文本);
                    输出.截图模式 = true;
                }
                else if (项 == "--screenshot-size")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    const std::size_t 分隔 = 文本.find_first_of("xX*");
                    if (分隔 == std::string::npos)
                    {
                        错误 = "--screenshot-size 需为 宽x高，例如 1280x800";
                        return false;
                    }
                    const int 宽 = std::atoi(文本.substr(0, 分隔).c_str());
                    const int 高 = std::atoi(文本.substr(分隔 + 1).c_str());
                    if (宽 < 64 || 高 < 64 || 宽 > 8192 || 高 > 8192)
                    {
                        错误 = "--screenshot-size 宽高需在 64..8192 之间";
                        return false;
                    }
                    输出.截图.宽 = static_cast<uint32_t>(宽);
                    输出.截图.高 = static_cast<uint32_t>(高);
                }
                else if (项 == "--screenshot-frames")
                {
                    std::string 文本;
                    if (!取值(文本))
                        return false;
                    const int 数量 = std::atoi(文本.c_str());
                    if (数量 < 1)
                    {
                        错误 = "--screenshot-frames 必须大于 0";
                        return false;
                    }
                    输出.截图.帧数 = static_cast<uint32_t>(数量);
                }
                else if (项 == "--here")
                {
                    //显式以当前工作目录为运行时基准；与默认行为一致，供右键菜单稳定调用
                }
                else if (项 == "--help" || 项 == "-h")
                {
                    帮助_打印();
                    std::exit(0);
                }
                else if (项.rfind("--gtest_", 0) == 0)
                {
                    //原样透传，保留用户写的原始参数
                    输出.透传参数.push_back(参数[下标]);
                }
                else
                {
                    错误 = "未知选项：" + 参数[下标];
                    return false;
                }
            }
            return true;
        }

        //按 --package 筛选（标识去重）
        void 包_筛选(std::vector<测试包>& 包集, const std::vector<std::string>& 筛选)
        {
            //未指定筛选时保留全部
            if (筛选.empty())
                return;
            std::vector<测试包> 保留;
            for (const auto& 包 : 包集)
            {
                //命中任一标识即保留
                for (const auto& 标识 : 筛选)
                {
                    if (包.标识 == 标识)
                    {
                        保留.push_back(包);
                        break;
                    }
                }
            }
            包集.swap(保留);
        }

        //写出 JSON 文件
        bool 文件_写出(const std::filesystem::path& 路径, const nlohmann::json& 内容, std::string& 错误)
        {
            std::ofstream 输出(路径, std::ios::binary);
            //文件无法打开
            if (!输出)
            {
                错误 = "无法写出结果文件：" + 编码_路径到utf8(路径);
                return false;
            }
            输出 << 内容.dump(2);
            return true;
        }

        //列举模式
        int 列举_执行(const 选项& 选项值, const std::vector<包准备>& 准备集,
            const Test_Selection_Model& 模型, const std::vector<std::string>& 发现错误)
        {
            nlohmann::json 根;
            根["tester"] = "SilverTester";
            根["packages"] = nlohmann::json::array();

            //按包分组输出模型中的套件
            std::string 当前包;
            nlohmann::json 包结果;
            for (const auto& 套件 : 模型.suite_table_get())
            {
                //切换包时收尾上一包
                if (套件.package != 当前包)
                {
                    if (!当前包.empty())
                        根["packages"].push_back(std::move(包结果));
                    当前包 = 套件.package;
                    包结果 = nlohmann::json::object();
                    包结果["id"] = 当前包;
                    包结果["suites"] = nlohmann::json::array();
                    std::printf("[%s]\n", 当前包.c_str());
                }
                std::printf("  %s (%zu)\n", 套件.name.c_str(), 套件.case_list.size());

                nlohmann::json 套件结果;
                套件结果["name"] = 套件.name;
                套件结果["cases"] = 套件.case_list.size();
                包结果["suites"].push_back(std::move(套件结果));
            }
            if (!当前包.empty())
                根["packages"].push_back(std::move(包结果));

            //列举失败的包
            for (const auto& 准备 : 准备集)
            {
                if (准备.列举错误.empty())
                    continue;
                std::printf("[%s] 错误：%s\n", 准备.包.标识.c_str(), 准备.列举错误.c_str());
            }
            for (const auto& 文本 : 发现错误)
                std::fprintf(stderr, "警告：%s\n", 文本.c_str());

            根["summary"] = {
                {"suites", 模型.suite_count()},
                {"cases", 模型.case_count()}
            };
            std::printf("\n合计：套件 %zu / 用例 %zu\n", 模型.suite_count(), 模型.case_count());

            //按需写出 JSON
            if (!选项值.输出json.empty())
            {
                std::string 错误;
                if (!文件_写出(选项值.输出json, 根, 错误))
                {
                    std::fprintf(stderr, "错误：%s\n", 错误.c_str());
                    return 2;
                }
            }
            return 0;
        }

        //分片预演：打印各包分片计划（不执行）
        int 列举_分片(const 选项& 选项值, const std::vector<运行包>& 运行包集,
            const Test_Selection_Model& 模型)
        {
            const 并行全局 全局 = 并行状态_全局获取();
            const 并行命令行 命令行 = 并行状态_命令行获取();
            const std::vector<std::string> 选中用例 = 模型.selected_cases();
            int 退出码 = 0;

            for (const 运行包& 运行项 : 运行包集)
            {
                const 并行覆盖* 清单覆盖 = 运行项.包.有并行配置 ? &运行项.包.并行 : nullptr;
                const 并行覆盖* 命令行覆盖 = 命令行.有覆盖 ? &命令行.覆盖 : nullptr;
                const 并行配置 配置 = 并行配置_合并(全局, 运行项.包.标识,
                    运行项.包.需要显卡, 清单覆盖, 命令行覆盖);

                //读取该包的历史套件权重
                const std::filesystem::path 权重路径 = 运行记录_目录获取()
                    / 编码_utf8到路径("并行权重")
                    / 编码_utf8到路径(运行项.包.标识 + ".json");
                std::map<std::string, double> 权重;
                std::string 权重错误;
                权重_读取(权重路径, 权重, 权重错误);

                分片计划 计划;
                std::string 计划错误;
                if (!分片计划_构建(运行项.包.标识, 运行项.包.需要显卡, 运行项.套件,
                    选中用例, 选项值.过滤串, 配置, 权重, 计划, 计划错误))
                {
                    std::fprintf(stderr, "错误：[%s] %s\n",
                        运行项.包.标识.c_str(), 计划错误.c_str());
                    退出码 = 2;
                    continue;
                }

                std::printf("[%s] %s（jobs=%d，split=%s，tier=%s）\n", 运行项.包.标识.c_str(),
                    计划.说明.c_str(), 配置.jobs, 配置.split.c_str(), 配置.tier.c_str());
                //分层下无可用用例
                if (计划.分片表.empty())
                {
                    std::printf("  本轮跳过\n\n");
                    continue;
                }
                for (std::size_t 序号 = 0; 序号 < 计划.分片表.size(); ++序号)
                {
                    const 分片& 片 = 计划.分片表[序号];
                    std::printf("  分片 %zu：估算 %d 例 / %.1f s · %zu 个套件\n",
                        序号 + 1, 片.用例数, 片.估算秒, 片.套件.size());
                    std::printf("    套件：");
                    for (std::size_t i = 0; i < 片.套件.size() && i < 8; ++i)
                        std::printf("%s%s", i == 0 ? "" : ", ", 片.套件[i].c_str());
                    //超出 8 个只显示省略
                    if (片.套件.size() > 8)
                        std::printf(" ……");
                    std::printf("\n");
                }
                std::printf("\n");
            }
            return 退出码;
        }

        //执行模式
        int 运行_执行模式(const 选项& 选项值, std::vector<运行包>& 运行包集,
            Test_Selection_Model& 模型, Test_Runner& 运行器)
        {
            //图形界面优先（缺省交互形态）
            if (选项值.选择器 == "window")
            {
                if (!图形操作界面_运行(模型, std::move(运行包集), 选项值.详细,
                    选项值.截图模式 ? &选项值.截图 : nullptr))
                    return 2;
                return 0;
            }

            //直接过滤串优先
            if (!选项值.过滤串.empty())
            {
                运行器.filter_set(选项值.过滤串);
                //过滤串模式下用例清单为空，仍需入队
                运行器.request_run(std::vector<std::string>{});
            }
            else
            {
                //控制台编号选择：复用旧选择菜单（会改写模型勾选态）
                if (选项值.选择器 == "console")
                {
                    std::string 过滤串;
                    控制台选择菜单_运行(模型, 过滤串);
                }
                else
                {
                    模型.all_check();
                }

                //按勾选结果生成用例清单
                const std::vector<std::string> 用例清单 = 模型.selected_cases();
                if (用例清单.empty())
                {
                    std::fprintf(stderr, "错误：未选择任何用例\n");
                    return 2;
                }
                if (!运行器.request_run(用例清单))
                {
                    std::fprintf(stderr, "错误：运行请求被拒绝\n");
                    return 2;
                }
            }

            //设置测试包并执行（先留一份包表用于环境快照）
            std::vector<测试包> 环境包表;
            for (const 运行包& 项 : 运行包集)
                环境包表.push_back(项.包);
            运行器.packages_set(std::move(运行包集), 选项值.详细);
            运行器.poll_on_caller();

            //整轮无失败时刷新源码追踪基线
            if (运行器.last_exit_code() == 0)
                源码追踪_基线更新(运行器.green_packages_snapshot());

            //汇总
            std::vector<Round_Summary> 轮次集;
            运行器.rounds_snapshot(轮次集);
            std::vector<Case_Result> 结果集;
            运行器.cases_snapshot(结果集, 10000);
            const std::vector<std::string> 错误集 = 运行器.errors_snapshot();

            for (const auto& 轮 : 轮次集)
            {
                std::printf("第 %llu 轮：用例 %llu / 通过 %llu / 失败 %llu / 跳过 %llu   %lld ms\n",
                    static_cast<unsigned long long>(轮.round),
                    static_cast<unsigned long long>(轮.total),
                    static_cast<unsigned long long>(轮.passed),
                    static_cast<unsigned long long>(轮.failed),
                    static_cast<unsigned long long>(轮.skipped),
                    static_cast<long long>(轮.elapsed_ms));
            }

            //失败明细
            for (const auto& 结果 : 结果集)
            {
                if (结果.status != Case_Status::Failed)
                    continue;
                std::printf("  [失败] %s.%s\n", 结果.suite.c_str(), 结果.name.c_str());
                for (const auto& 行 : 结果.failures)
                    std::printf("      %s\n", 行.c_str());
            }

            //包级错误
            for (const auto& 文本 : 错误集)
                std::fprintf(stderr, "错误：%s\n", 文本.c_str());

            //JSON
            if (!选项值.输出json.empty())
            {
                nlohmann::json 根;
                根["tester"] = "SilverTester";
                根["results"] = nlohmann::json::array();
                for (const auto& 结果 : 结果集)
                {
                    nlohmann::json 用例;
                    用例["suite"] = 结果.suite;
                    用例["name"] = 结果.name;
                    用例["ms"] = 结果.elapsed_ms;
                    //状态转文本
                    if (结果.status == Case_Status::Failed)
                        用例["status"] = "failed";
                    else if (结果.status == Case_Status::Skipped)
                        用例["status"] = "skipped";
                    else
                        用例["status"] = "passed";
                    if (!结果.failures.empty())
                        用例["failures"] = 结果.failures;
                    根["results"].push_back(std::move(用例));
                }

                nlohmann::json 汇总;
                汇总["total"] = 0;
                汇总["passed"] = 0;
                汇总["failed"] = 0;
                汇总["skipped"] = 0;
                汇总["ms"] = 0;
                for (const auto& 轮 : 轮次集)
                {
                    汇总["total"] = 汇总["total"].get<uint64_t>() + 轮.total;
                    汇总["passed"] = 汇总["passed"].get<uint64_t>() + 轮.passed;
                    汇总["failed"] = 汇总["failed"].get<uint64_t>() + 轮.failed;
                    汇总["skipped"] = 汇总["skipped"].get<uint64_t>() + 轮.skipped;
                    汇总["ms"] = 汇总["ms"].get<long long>() + 轮.elapsed_ms;
                }
                根["summary"] = 汇总;

                std::string 错误;
                if (!文件_写出(选项值.输出json, 根, 错误))
                {
                    std::fprintf(stderr, "错误：%s\n", 错误.c_str());
                    return 2;
                }
            }

            //JUnit 报告（供 CI 使用）
            if (!选项值.输出junit.empty())
            {
                运行记录 记录;
                记录.时间 = 运行记录_当前时间();
                记录.轮号 = 轮次集.empty() ? 0 : 轮次集.back().round;
                记录.耗时毫秒 = 轮次集.empty() ? 0 : 轮次集.back().elapsed_ms;
                for (const auto& 轮 : 轮次集)
                {
                    记录.汇总.total += 轮.total;
                    记录.汇总.passed += 轮.passed;
                    记录.汇总.failed += 轮.failed;
                    记录.汇总.skipped += 轮.skipped;
                    记录.汇总.不稳定数 += 轮.不稳定数;
                }
                记录.汇总.elapsed_ms = 记录.耗时毫秒;
                记录.用例 = 结果集;
                记录.包级错误 = 错误集;
                运行记录_环境采集(环境包表, 记录.环境);

                std::string 报告错误;
                if (!测试报告_写出JUnit(记录, 选项值.输出junit, 报告错误))
                {
                    std::fprintf(stderr, "错误：%s\n", 报告错误.c_str());
                    return 2;
                }
            }

            //错误优先于用例失败
            if (!错误集.empty())
                return 2;
            return 运行器.last_exit_code() != 0 ? 1 : 0;
        }

        //入口实现
        int 银测_主(int 参数个数, wchar_t** 参数表)
        {
            //控制台切 UTF-8，保证中文用例名可读
            ::SetConsoleOutputCP(CP_UTF8);

            //命令行参数统一转 UTF-8
            std::vector<std::string> 参数;
            for (int 下标 = 1; 下标 < 参数个数; ++下标)
                参数.push_back(编码_宽到utf8(参数表[下标]));

            //解析选项
            选项 选项值;
            std::string 错误;
            if (!选项_解析(参数, 选项值, 错误))
            {
                std::fprintf(stderr, "错误：%s\n\n", 错误.c_str());
                帮助_打印();
                return 2;
            }
            //未指定动作时默认执行并开图形界面（双击即可使用）
            if (!选项值.列举 && !选项值.运行)
                选项值.运行 = true;
            //截图模式强制图形界面
            if (选项值.截图模式)
            {
                选项值.运行 = true;
                选项值.选择器 = "window";
                选项值.选择器已指定 = true;
            }
            //未显式指定选择器：无过滤串走图形界面，有过滤串走无界面（仅执行模式）
            if (选项值.运行 && !选项值.选择器已指定)
                选项值.选择器 = 选项值.过滤串.empty() ? "window" : "off";
            //运行时目录：当前工作目录/.SilverTest（消费者需提前创建）
            const std::filesystem::path 工作目录 = std::filesystem::current_path();
            运行时目录_设置(工作目录 / 编码_utf8到路径(".SilverTest"));
            if (!运行时目录_存在())
            {
                const std::string 错误文本 = "运行时目录不存在："
                    + 编码_路径到utf8(运行时目录_获取())
                    + "\n请先在当前目录创建 .SilverTest 目录，并在其中放置 packages/ 与测试器配置.json";
                std::fprintf(stderr, "错误：%s\n", 错误文本.c_str());
                //图形模式补一个消息框，避免右键启动时看不到错误
                if (选项值.运行 && 选项值.选择器 == "window")
                    图形模式错误提示(错误文本);
                return 2;
            }
            //缺省包目录为运行时目录/packages
            if (选项值.包目录.empty())
                选项值.包目录 = 运行时路径_获取("packages");

            //测试器设置：配置文件位于运行时目录；记录目录可在界面修改并跨会话保留
            设置_初始化(运行时路径_获取("测试器配置.json"));
            const 测试器设置 用户设置 = 设置_读取();
            std::filesystem::path 记录目录 = 用户设置.记录目录;
            //未配置时使用默认目录
            if (记录目录.empty())
                记录目录 = 设置_默认记录目录();
            //命令行显式指定优先（仅本次生效，不写回配置）
            if (!选项值.记录目录.empty())
                记录目录 = 选项值.记录目录;
            运行记录_目录设置(记录目录);
            //并行配置（全局 + 命令行覆盖）
            并行状态_设置(用户设置.并行, 选项值.并行);

            //扫描测试包
            std::vector<std::string> 发现错误;
            std::vector<测试包> 包集 = 测试包_扫描(选项值.包目录, 发现错误);
            包_筛选(包集, 选项值.包筛选);
            if (包集.empty())
            {
                const std::string 错误文本 = "没有可用测试包（目录："
                    + 编码_路径到utf8(选项值.包目录) + "）";
                std::fprintf(stderr, "错误：%s\n", 错误文本.c_str());
                //图形模式补一个消息框，避免右键启动时看不到错误
                if (选项值.运行 && 选项值.选择器 == "window")
                    图形模式错误提示(错误文本);
                return 2;
            }

            //缺失可执行文件：按清单 build 段自动构建（逐个执行，失败不阻塞其余包）
            std::map<std::string, std::string> 构建错误表;
            for (auto& 包 : 包集)
            {
                //可执行文件已存在
                if (测试包_可执行文件存在(包))
                    continue;
                //未配置构建方式：留给列举阶段给出明确错误
                if (!包.有构建配置)
                    continue;
                std::printf("[构建] %s：可执行文件缺失，开始构建…\n", 包.标识.c_str());
                std::fflush(stdout);
                std::string 构建错误;
                if (测试包_构建(包, 选项值.详细, 构建错误))
                    std::printf("[构建] %s：完成\n", 包.标识.c_str());
                else
                {
                    std::fprintf(stderr, "[构建] %s 失败：%s\n",
                        包.标识.c_str(), 构建错误.c_str());
                    构建错误表[包.标识] = 构建错误;
                }
            }

            //逐包列举套件，同时准备运行包与建树来源
            std::vector<包准备> 准备集;
            std::vector<运行包> 运行包集;
            std::vector<Package_Suite> 建树来源;
            for (auto& 包 : 包集)
            {
                包准备 准备;
                准备.包 = 包;
                //命令行超时优先于清单配置
                if (选项值.超时毫秒 >= 0)
                    准备.包.超时毫秒 = 选项值.超时毫秒;
                //透传参数追加到包自带参数之后
                for (const auto& 透传 : 选项值.透传参数)
                    准备.包.附加参数.push_back(透传);

                //自动构建失败：直接记为列举错误
                const auto 构建命中 = 构建错误表.find(准备.包.标识);
                if (构建命中 != 构建错误表.end())
                {
                    准备.列举错误 = "自动构建失败：" + 构建命中->second;
                    准备集.push_back(std::move(准备));
                    continue;
                }
                //可执行文件仍缺失且没有构建配置
                if (!测试包_可执行文件存在(准备.包))
                {
                    准备.列举错误 = "测试包可执行文件不存在且未配置 build："
                        + 编码_路径到utf8(准备.包.可执行文件);
                    准备集.push_back(std::move(准备));
                    continue;
                }

                std::string 列举错误;
                if (!运行_列举(准备.包, 准备.套件, 列举错误))
                    准备.列举错误 = 列举错误;
                else
                {
                    //建树来源与运行包同源
                    const Test_Layer 层级 = 层级_映射(准备.包.标识);
                    for (const auto& 套件 : 准备.套件)
                        建树来源.push_back(Package_Suite{ 准备.包.标识, 套件.名称, 套件.用例, 层级 });
                    运行包集.push_back(运行包{ 准备.包, 准备.套件 });
                }
                准备集.push_back(std::move(准备));
            }

            //登记可用包（层级状态用）
            std::vector<std::string> 可用标识;
            for (const auto& 项 : 运行包集)
                可用标识.push_back(项.包.标识);
            层级_测试包设置(可用标识);

            //建立选择模型（复用旧选择模型逻辑）
            Test_Selection_Model 模型;
            模型.suite_tree_build(建树来源);

            //分片预演：只打印计划，不启动测试
            if (选项值.列举分片)
                return 列举_分片(选项值, 运行包集, 模型);

            //源码追踪：只对可列举的测试包建立配置
            std::vector<测试包> 追踪包集;
            for (const 运行包& 项 : 运行包集)
                追踪包集.push_back(项.包);
            //图形模式放到后台线程，避免开窗前卡住
            const bool 图形模式 = 选项值.运行 && 选项值.选择器 == "window";
            if (图形模式)
                源码追踪_扫描_异步(追踪包集);
            else
                源码追踪_扫描(追踪包集);

            //用例源码索引：图形模式同样放后台，控制台模式无需索引
            const bool 需要用例源码 = 选项值.运行 && 选项值.选择器 == "window";
            if (需要用例源码)
                用例源码索引_扫描_异步(追踪包集);

            //表头
            std::printf("SilverTester · 测试编排平台\n");
            std::printf("测试包目录：%s\n\n", 编码_路径到utf8(选项值.包目录).c_str());

            //源码追踪摘要（图形模式由界面展示，不在这里阻塞）
            if (!图形模式 && 源码追踪_已启用())
            {
                const std::size_t 失效套件数 = 源码追踪_失效套件数();
                const std::size_t 失效包数 = 源码追踪_失效包数();
                if (失效套件数 > 0 || 失效包数 > 0)
                {
                    std::printf("源码追踪：%zu 个套件、%zu 个测试包关联源码已变更（可能失效）\n\n",
                        失效套件数, 失效包数);
                }
                else
                {
                    const std::vector<std::string> 缺失包列表 = 源码追踪_基线缺失包列表();
                    if (!缺失包列表.empty())
                    {
                        std::string 文本;
                        for (std::size_t 序号 = 0; 序号 < 缺失包列表.size(); ++序号)
                        {
                            if (序号 != 0)
                                文本 += "、";
                            文本 += 缺失包列表[序号];
                        }
                        std::printf("源码追踪：已启用，尚无基线：%s（成功运行后建立）\n\n",
                            文本.c_str());
                    }
                    else
                        std::printf("源码追踪：已启用，未发现源码变更\n\n");
                }
            }

            //分派动作
            int 退出码 = 0;
            if (选项值.列举)
            {
                退出码 = 列举_执行(选项值, 准备集, 模型, 发现错误);
            }
            else
            {
                Test_Runner 运行器;
                运行器.ui_install();
                退出码 = 运行_执行模式(选项值, 运行包集, 模型, 运行器);
            }

            //结束后是否等待（复用旧判定；截图模式直接退出）
            if (选项值.运行 && !选项值.截图模式 &&
                (选项值.等待 || 需要等待退出(选项值.选择器, !选项值.透传参数.empty(), 选项值.选择器已指定)))
            {
                std::printf("\n按回车键退出...");
                std::getchar();
            }
            return 退出码;
        }
    }

    //判断测试跑完后是否需要停住等待用户
    bool 需要等待退出(const std::string& 选择模式, bool 命令行带过滤, bool 显式选择器)
    {
        //off：直接退出
        if (选择模式 == "off")
            return false;
        //自动化：带了过滤且未显式指定选择器
        if (!显式选择器 && 命令行带过滤)
            return false;
        return true;
    }
}


//宽字符入口
int wmain(int 参数个数, wchar_t** 参数表)
{
    return 银测::银测_主(参数个数, 参数表);
}
