//并行调度 —— 实现（配置解析、分片计划、套件权重、进程配额）
#include "并行调度.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <set>
#include <unordered_set>
#include <utility>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //保护运行时并行状态
        std::mutex 状态锁;
        //全局并行配置
        并行全局 全局状态;
        //命令行并行配置
        并行命令行 命令行状态;

        //去掉首尾空白
        std::string 去空白(const std::string& 文本)
        {
            const std::size_t 起点 = 文本.find_first_not_of(" \t\r\n");
            //全空白
            if (起点 == std::string::npos)
                return std::string();
            const std::size_t 终点 = 文本.find_last_not_of(" \t\r\n");
            return 文本.substr(起点, 终点 - 起点 + 1);
        }

        //拆分方式是否合法
        bool 拆分方式合法(const std::string& 方式)
        {
            return 方式 == "none" || 方式 == "suite" || 方式 == "case" || 方式 == "explicit";
        }

        //分层是否合法
        bool 分层合法(const std::string& 分层)
        {
            return 分层 == "all" || 分层 == "fast" || 分层 == "slow";
        }

        //读取可选整数
        bool 读整数(const nlohmann::json& 根, const char* 键, std::optional<int>& 目标,
            std::string& 错误)
        {
            //字段不存在即跳过
            if (!根.contains(键))
                return true;
            //类型必须为整数
            if (!根[键].is_number_integer())
            {
                错误 = std::string("parallel.") + 键 + " 必须是整数";
                return false;
            }
            const int 值 = 根[键].get<int>();
            //取值必须为正
            if (值 < 1)
            {
                错误 = std::string("parallel.") + 键 + " 必须大于 0";
                return false;
            }
            目标 = 值;
            return true;
        }

        //读取可选布尔
        bool 读布尔(const nlohmann::json& 根, const char* 键, std::optional<bool>& 目标,
            std::string& 错误)
        {
            //字段不存在即跳过
            if (!根.contains(键))
                return true;
            //类型必须为布尔
            if (!根[键].is_boolean())
            {
                错误 = std::string("parallel.") + 键 + " 必须是布尔值";
                return false;
            }
            目标 = 根[键].get<bool>();
            return true;
        }

        //读取可选字符串
        bool 读字符串(const nlohmann::json& 根, const char* 键, std::optional<std::string>& 目标,
            std::string& 错误)
        {
            //字段不存在即跳过
            if (!根.contains(键))
                return true;
            //类型必须为字符串
            if (!根[键].is_string())
            {
                错误 = std::string("parallel.") + 键 + " 必须是字符串";
                return false;
            }
            目标 = 根[键].get<std::string>();
            return true;
        }

        //读取可选字符串数组
        bool 读字符串数组(const nlohmann::json& 根, const char* 键,
            std::optional<std::vector<std::string>>& 目标, std::string& 错误)
        {
            //字段不存在即跳过
            if (!根.contains(键))
                return true;
            //类型必须为数组
            if (!根[键].is_array())
            {
                错误 = std::string("parallel.") + 键 + " 必须是字符串数组";
                return false;
            }
            std::vector<std::string> 结果;
            for (const auto& 项 : 根[键])
            {
                //数组项必须为字符串
                if (!项.is_string())
                {
                    错误 = std::string("parallel.") + 键 + " 的数组项必须是字符串";
                    return false;
                }
                结果.push_back(项.get<std::string>());
            }
            目标 = std::move(结果);
            return true;
        }

        //读取可选分组（每组 = 字符串或字符串数组）
        bool 读分组(const nlohmann::json& 根, const char* 键,
            std::optional<std::vector<std::vector<std::string>>>& 目标, std::string& 错误)
        {
            //字段不存在即跳过
            if (!根.contains(键))
                return true;
            //类型必须为数组
            if (!根[键].is_array())
            {
                错误 = std::string("parallel.") + 键 + " 必须是数组";
                return false;
            }
            std::vector<std::vector<std::string>> 结果;
            for (const auto& 组 : 根[键])
            {
                std::vector<std::string> 片段;
                //单字符串视为一个片段
                if (组.is_string())
                    片段.push_back(组.get<std::string>());
                else if (组.is_array())
                {
                    for (const auto& 项 : 组)
                    {
                        //组内项必须为字符串
                        if (!项.is_string())
                        {
                            错误 = std::string("parallel.") + 键 + " 的组内项必须是字符串";
                            return false;
                        }
                        片段.push_back(项.get<std::string>());
                    }
                }
                else
                {
                    错误 = std::string("parallel.") + 键 + " 的组必须是字符串或字符串数组";
                    return false;
                }
                结果.push_back(std::move(片段));
            }
            目标 = std::move(结果);
            return true;
        }

        //套件名是否命中规则（精确或 前缀*）
        bool 套件匹配(const std::string& 名称, const std::string& 规则)
        {
            //单个星号匹配全部
            if (规则 == "*")
                return true;
            //前缀通配
            if (!规则.empty() && 规则.back() == '*')
                return 名称.rfind(规则.substr(0, 规则.size() - 1), 0) == 0;
            return 名称 == 规则;
        }

        //套件是否通过 include/exclude 过滤
        bool 套件通过(const 并行配置& 配置, const std::string& 名称)
        {
            //白名单为空表示全部通过
            bool 命中白名单 = 配置.include.empty();
            for (const std::string& 规则 : 配置.include)
            {
                if (套件匹配(名称, 规则))
                {
                    命中白名单 = true;
                    break;
                }
            }
            //未命中白名单
            if (!命中白名单)
                return false;
            //命中黑名单即排除
            for (const std::string& 规则 : 配置.exclude)
            {
                if (套件匹配(名称, 规则))
                    return false;
            }
            return true;
        }

        //取默认权重（已知识套件的平均值；全无时 1 秒）
        double 默认权重(const std::map<std::string, double>& 权重)
        {
            //无历史权重
            if (权重.empty())
                return 1.0;
            double 总和 = 0.0;
            for (const auto& 项 : 权重)
                总和 += 项.second;
            return 总和 / static_cast<double>(权重.size());
        }

        //取套件权重
        double 取权重(const std::map<std::string, double>& 权重, const std::string& 套件,
            double 缺省)
        {
            const auto 命中 = 权重.find(套件);
            return 命中 == 权重.end() ? 缺省 : 命中->second;
        }

        //拼接过滤片段
        std::string 过滤片段_连接(const std::vector<std::string>& 片段)
        {
            std::string 结果;
            for (std::size_t 序号 = 0; 序号 < 片段.size(); ++序号)
            {
                if (序号 != 0)
                    结果 += ":";
                结果 += 片段[序号];
            }
            return 结果;
        }

        //套件去重（保持顺序）
        void 套件去重(std::vector<std::string>& 套件)
        {
            std::unordered_set<std::string> 已见;
            std::vector<std::string> 结果;
            结果.reserve(套件.size());
            for (const std::string& 项 : 套件)
            {
                if (已见.insert(项).second)
                    结果.push_back(项);
            }
            套件 = std::move(结果);
        }

        //单个分片过滤串过长时的拆分（按用例，其次按套件）
        void 拆分过长分片(分片计划& 计划, std::size_t 上限)
        {
            std::vector<分片> 结果;
            for (分片& 片 : 计划.分片表)
            {
                //长度未超限或不可拆
                if (片.过滤串.size() <= 上限 || (片.用例全名.size() <= 1 && 片.套件.size() <= 1))
                {
                    结果.push_back(std::move(片));
                    continue;
                }

                //优先按用例装箱
                if (!片.用例全名.empty())
                {
                    分片 当前;
                    for (const std::string& 全名 : 片.用例全名)
                    {
                        //加当前用例会超长则先收口
                        if (!当前.过滤串.empty() && 当前.过滤串.size() + 1 + 全名.size() > 上限)
                        {
                            套件去重(当前.套件);
                            结果.push_back(std::move(当前));
                            当前 = 分片{};
                        }
                        当前.过滤串 = 当前.过滤串.empty() ? 全名 : (当前.过滤串 + ":" + 全名);
                        当前.用例全名.push_back(全名);
                        当前.用例数 += 1;
                        const std::size_t 点 = 全名.find('.');
                        if (点 != std::string::npos)
                            当前.套件.push_back(全名.substr(0, 点));
                    }
                    //收尾
                    if (!当前.过滤串.empty())
                    {
                        套件去重(当前.套件);
                        结果.push_back(std::move(当前));
                    }
                    continue;
                }

                //其次按套件装箱（每片用 套件.*）
                分片 当前;
                for (const std::string& 套件 : 片.套件)
                {
                    const std::string 片段 = 套件 + ".*";
                    //加当前套件会超长则先收口
                    if (!当前.过滤串.empty() && 当前.过滤串.size() + 1 + 片段.size() > 上限)
                    {
                        结果.push_back(std::move(当前));
                        当前 = 分片{};
                    }
                    当前.过滤串 = 当前.过滤串.empty() ? 片段 : (当前.过滤串 + ":" + 片段);
                    当前.套件.push_back(套件);
                    当前.用例数 += 片.用例数 / static_cast<int>((std::max)(片.套件.size(), std::size_t(1)));
                }
                //收尾
                if (!当前.过滤串.empty())
                    结果.push_back(std::move(当前));
            }
            计划.分片表 = std::move(结果);
        }

        //显式分组构建
        bool 构建显式分组(const std::vector<套件清单项>& 套件表,
            const std::unordered_map<std::string, std::unordered_set<std::string>>& 已选,
            const std::map<std::string, double>& 权重, double 缺省权重,
            const 并行配置& 配置, const std::unordered_set<std::string>* 仅限套件,
            分片计划& 输出, std::string& 错误)
        {
            //未配置分组
            if (配置.groups.empty())
            {
                错误 = "split=explicit 但 groups 为空";
                return false;
            }

            //套件 → 所属分组（用于重叠检测）
            std::unordered_map<std::string, int> 归属;
            //全局已出现的模式（用于重复检测）
            std::unordered_set<std::string> 已见模式;

            for (std::size_t 组序号 = 0; 组序号 < 配置.groups.size(); ++组序号)
            {
                const std::vector<std::string>& 组 = 配置.groups[组序号];
                //空组无效
                if (组.empty())
                {
                    错误 = "显式分组的第 " + std::to_string(组序号 + 1) + " 组为空";
                    return false;
                }

                std::vector<std::string> 过滤片段;
                std::vector<std::string> 组套件;
                for (const std::string& 原始 : 组)
                {
                    std::string 模式 = 去空白(原始);
                    //空模式无效
                    if (模式.empty())
                    {
                        错误 = "显式分组中存在空模式";
                        return false;
                    }
                    //跨组重复模式无效
                    if (!已见模式.insert(模式).second)
                    {
                        错误 = "显式分组中的模式重复：" + 模式;
                        return false;
                    }

                    //判断是否为套件级模式，并提取匹配基
                    bool 套件级 = true;
                    bool 前缀 = false;
                    std::string 基 = 模式;
                    if (基 == "*")
                    {
                        基.clear();
                        前缀 = true;
                    }
                    else if (基.size() >= 2 && 基.compare(基.size() - 2, 2, ".*") == 0)
                    {
                        基 = 基.substr(0, 基.size() - 2);
                        前缀 = true;
                    }
                    else if (!基.empty() && 基.back() == '*')
                    {
                        基.pop_back();
                        前缀 = true;
                    }
                    else if (基.find('.') != std::string::npos)
                    {
                        套件级 = false;
                        基 = 基.substr(0, 基.find('.'));
                    }

                    //展开命中套件
                    std::vector<std::string> 命中;
                    for (const 套件清单项& 套件 : 套件表)
                    {
                        const bool 匹配 = 前缀
                            ? (基.empty() || 套件.名称.rfind(基, 0) == 0)
                            : (套件.名称 == 基);
                        if (匹配)
                            命中.push_back(套件.名称);
                    }
                    //模式未命中任何套件
                    if (命中.empty())
                    {
                        错误 = "显式分组的模式未匹配任何套件：" + 模式;
                        return false;
                    }

                    //分层约束：只保留当前分层允许的套件
                    if (仅限套件 != nullptr)
                    {
                        std::vector<std::string> 保留;
                        for (const std::string& 套件 : 命中)
                        {
                            if (仅限套件->count(套件) != 0)
                                保留.push_back(套件);
                        }
                        命中 = std::move(保留);
                        //本模式在当前分层下无套件，跳过该模式
                        if (命中.empty())
                            continue;
                    }

                    //套件级模式做重叠检测
                    if (套件级)
                    {
                        for (const std::string& 套件 : 命中)
                        {
                            const auto 插入 = 归属.emplace(套件, static_cast<int>(组序号));
                            //同一套件出现在多个分组
                            if (!插入.second)
                            {
                                错误 = "套件 " + 套件 + " 同时出现在显式分组的第 "
                                    + std::to_string(插入.first->second + 1) + " 组与第 "
                                    + std::to_string(组序号 + 1) + " 组";
                                return false;
                            }
                            组套件.push_back(套件);
                        }
                    }
                    else
                    {
                        //用例级模式只做套件存在性校验，不做排他声明
                        for (const std::string& 套件 : 命中)
                            组套件.push_back(套件);
                    }

                    //裸套件名补 .*，保证 gtest 能匹配
                    if (模式.find('.') == std::string::npos && 模式.find('*') == std::string::npos)
                        模式 += ".*";
                    过滤片段.push_back(模式);
                }

                分片 片;
                片.套件 = std::move(组套件);
                套件去重(片.套件);
                //分层约束下按实际保留套件重建过滤串，避免把慢层套件也跑进去
                if (仅限套件 != nullptr)
                {
                    过滤片段.clear();
                    for (const std::string& 套件 : 片.套件)
                        过滤片段.push_back(套件 + ".*");
                }
                //整组在当前分层下无套件，跳过
                if (过滤片段.empty())
                    continue;
                片.过滤串 = 过滤片段_连接(过滤片段);
                //估算用例数与耗时
                for (const std::string& 套件 : 片.套件)
                {
                    const auto 选 = 已选.find(套件);
                    if (选 != 已选.end())
                        片.用例数 += static_cast<int>(选->second.size());
                    片.估算秒 += 取权重(权重, 套件, 缺省权重);
                }
                输出.分片表.push_back(std::move(片));
            }

            输出.说明 = "显式分组 " + std::to_string(输出.分片表.size()) + " 片";
            return true;
        }
    }

    //—— 配置解析 ——

    bool 并行覆盖_解析(const nlohmann::json& 根, 并行覆盖& 输出, std::string& 错误)
    {
        输出 = 并行覆盖{};
        //parallel 必须是对象
        if (!根.is_object())
        {
            错误 = "parallel 必须是对象";
            return false;
        }
        if (!读整数(根, "jobs", 输出.jobs, 错误))
            return false;
        if (!读字符串(根, "split", 输出.split, 错误))
            return false;
        if (输出.split.has_value() && !拆分方式合法(*输出.split))
        {
            错误 = "parallel.split 只能是 none / suite / case / explicit";
            return false;
        }
        if (!读布尔(根, "weighted", 输出.weighted, 错误))
            return false;
        if (!读字符串数组(根, "include", 输出.include, 错误))
            return false;
        if (!读字符串数组(根, "exclude", 输出.exclude, 错误))
            return false;
        if (!读布尔(根, "allow_gpu_shards", 输出.allow_gpu_shards, 错误))
            return false;
        if (!读分组(根, "groups", 输出.groups, 错误))
            return false;
        if (!读字符串数组(根, "slow_suites", 输出.slow_suites, 错误))
            return false;
        if (!读字符串(根, "tier", 输出.tier, 错误))
            return false;
        if (输出.tier.has_value() && !分层合法(*输出.tier))
        {
            错误 = "parallel.tier 只能是 all / fast / slow";
            return false;
        }
        return true;
    }

    bool 并行全局_解析(const nlohmann::json& 根, 并行全局& 输出, std::string& 错误)
    {
        输出 = 并行全局{};
        //parallel 必须是对象
        if (!根.is_object())
        {
            错误 = "parallel 必须是对象";
            return false;
        }

        //全局标量（与 defaults 分开读取，避免字段混用）
        std::optional<int> 包并发;
        std::optional<int> 进程上限;
        std::optional<bool> 显卡串行;
        if (!读整数(根, "package_jobs", 包并发, 错误))
            return false;
        if (!读整数(根, "max_processes", 进程上限, 错误))
            return false;
        if (!读布尔(根, "gpu_package_serial", 显卡串行, 错误))
            return false;
        if (包并发.has_value())
            输出.package_jobs = *包并发;
        if (进程上限.has_value())
            输出.max_processes = *进程上限;
        if (显卡串行.has_value())
            输出.gpu_package_serial = *显卡串行;

        //默认值
        if (根.contains("defaults"))
        {
            if (!并行覆盖_解析(根["defaults"], 输出.defaults, 错误))
            {
                错误 = "parallel.defaults：" + 错误;
                return false;
            }
        }

        //顶层分层默认（优先于 defaults.tier）
        if (根.contains("tier"))
        {
            if (!根["tier"].is_string())
            {
                错误 = "parallel.tier 必须是字符串";
                return false;
            }
            const std::string 分层 = 根["tier"].get<std::string>();
            if (!分层合法(分层))
            {
                错误 = "parallel.tier 只能是 all / fast / slow";
                return false;
            }
            输出.defaults.tier = 分层;
        }

        //按包覆盖
        if (根.contains("packages"))
        {
            if (!根["packages"].is_object())
            {
                错误 = "parallel.packages 必须是对象";
                return false;
            }
            for (const auto& 项 : 根["packages"].items())
            {
                并行覆盖 覆盖;
                std::string 包错误;
                if (!并行覆盖_解析(项.value(), 覆盖, 包错误))
                {
                    错误 = "parallel.packages." + 项.key() + "：" + 包错误;
                    return false;
                }
                输出.包覆盖[项.key()] = std::move(覆盖);
            }
        }
        return true;
    }

    nlohmann::json 并行全局_序列化(const 并行全局& 全局)
    {
        nlohmann::json 根;
        根["package_jobs"] = 全局.package_jobs;
        根["max_processes"] = 全局.max_processes;
        根["gpu_package_serial"] = 全局.gpu_package_serial;

        //默认覆盖
        nlohmann::json 默认;
        if (全局.defaults.jobs.has_value())
            默认["jobs"] = *全局.defaults.jobs;
        if (全局.defaults.split.has_value())
            默认["split"] = *全局.defaults.split;
        if (全局.defaults.weighted.has_value())
            默认["weighted"] = *全局.defaults.weighted;
        if (全局.defaults.include.has_value())
            默认["include"] = *全局.defaults.include;
        if (全局.defaults.exclude.has_value())
            默认["exclude"] = *全局.defaults.exclude;
        if (全局.defaults.allow_gpu_shards.has_value())
            默认["allow_gpu_shards"] = *全局.defaults.allow_gpu_shards;
        if (全局.defaults.groups.has_value())
            默认["groups"] = *全局.defaults.groups;
        if (全局.defaults.slow_suites.has_value())
            默认["slow_suites"] = *全局.defaults.slow_suites;
        if (全局.defaults.tier.has_value())
            默认["tier"] = *全局.defaults.tier;
        根["defaults"] = std::move(默认);

        //按包覆盖
        nlohmann::json 包表 = nlohmann::json::object();
        for (const auto& 项 : 全局.包覆盖)
        {
            const 并行覆盖& 覆盖 = 项.second;
            nlohmann::json 包;
            if (覆盖.jobs.has_value())
                包["jobs"] = *覆盖.jobs;
            if (覆盖.split.has_value())
                包["split"] = *覆盖.split;
            if (覆盖.weighted.has_value())
                包["weighted"] = *覆盖.weighted;
            if (覆盖.include.has_value())
                包["include"] = *覆盖.include;
            if (覆盖.exclude.has_value())
                包["exclude"] = *覆盖.exclude;
            if (覆盖.allow_gpu_shards.has_value())
                包["allow_gpu_shards"] = *覆盖.allow_gpu_shards;
            if (覆盖.groups.has_value())
                包["groups"] = *覆盖.groups;
            if (覆盖.slow_suites.has_value())
                包["slow_suites"] = *覆盖.slow_suites;
            if (覆盖.tier.has_value())
                包["tier"] = *覆盖.tier;
            包表[项.first] = std::move(包);
        }
        根["packages"] = std::move(包表);
        return 根;
    }

    //—— 运行时状态 ——

    void 并行状态_设置(const 并行全局& 全局, const 并行命令行& 命令行)
    {
        std::lock_guard<std::mutex> 锁(状态锁);
        全局状态 = 全局;
        命令行状态 = 命令行;
    }

    并行全局 并行状态_全局获取(void)
    {
        std::lock_guard<std::mutex> 锁(状态锁);
        return 全局状态;
    }

    并行命令行 并行状态_命令行获取(void)
    {
        std::lock_guard<std::mutex> 锁(状态锁);
        return 命令行状态;
    }

    //—— 合并 ——

    并行配置 并行配置_合并(const 并行全局& 全局, const std::string& 包标识, bool 需要显卡,
        const 并行覆盖* 清单覆盖, const 并行覆盖* 命令行覆盖)
    {
        并行配置 结果;
        //字段级覆盖
        auto 应用 = [&](const 并行覆盖* 覆盖)
        {
            if (覆盖 == nullptr)
                return;
            if (覆盖->jobs.has_value())
                结果.jobs = *覆盖->jobs;
            if (覆盖->split.has_value())
                结果.split = *覆盖->split;
            if (覆盖->weighted.has_value())
                结果.weighted = *覆盖->weighted;
            if (覆盖->include.has_value())
                结果.include = *覆盖->include;
            if (覆盖->exclude.has_value())
                结果.exclude = *覆盖->exclude;
            if (覆盖->allow_gpu_shards.has_value())
                结果.allow_gpu_shards = *覆盖->allow_gpu_shards;
            if (覆盖->groups.has_value())
                结果.groups = *覆盖->groups;
            if (覆盖->slow_suites.has_value())
                结果.slow_suites = *覆盖->slow_suites;
            if (覆盖->tier.has_value())
                结果.tier = *覆盖->tier;
        };
        应用(&全局.defaults);
        应用(清单覆盖);
        //用户按包覆盖（若存在）
        const auto 用户 = 全局.包覆盖.find(包标识);
        if (用户 != 全局.包覆盖.end())
            应用(&用户->second);
        应用(命令行覆盖);

        //取值兜底
        结果.jobs = (std::max)(1, (std::min)(结果.jobs, 256));
        结果.split = 拆分方式合法(结果.split) ? 结果.split : "none";
        结果.tier = 分层合法(结果.tier) ? 结果.tier : "all";
        //显卡包默认不分片
        if (需要显卡 && !结果.allow_gpu_shards)
            结果.jobs = 1;
        return 结果;
    }

    //—— 过滤串与分片 ——

    std::string 过滤串_由用例生成(const std::vector<std::string>& 用例清单,
        const std::vector<套件清单项>& 套件表)
    {
        //按套件聚合已选用例
        std::unordered_map<std::string, std::unordered_set<std::string>> 已选;
        for (const auto& 全名 : 用例清单)
        {
            const std::size_t 点 = 全名.find('.');
            //无分隔点的条目无法归套件
            if (点 == std::string::npos)
                continue;
            已选[全名.substr(0, 点)].insert(全名.substr(点 + 1));
        }

        std::vector<std::string> 片段;
        for (const auto& 套件 : 套件表)
        {
            const auto 迭代 = 已选.find(套件.名称);
            //本包未选中该套件
            if (迭代 == 已选.end())
                continue;
            //整套件全选压缩
            if (迭代->second.size() >= 套件.用例.size())
            {
                片段.push_back(套件.名称 + ".*");
                continue;
            }
            //部分勾选逐条列出
            for (const auto& 用例名 : 套件.用例)
            {
                if (迭代->second.count(用例名) != 0)
                    片段.push_back(套件.名称 + "." + 用例名);
            }
        }
        return 过滤片段_连接(片段);
    }

    bool 分片计划_构建(const std::string& 包标识, bool 需要显卡,
        const std::vector<套件清单项>& 套件表,
        const std::vector<std::string>& 选中用例,
        const std::string& 过滤串覆盖,
        const 并行配置& 配置,
        const std::map<std::string, double>& 权重,
        分片计划& 输出, std::string& 错误)
    {
        (void)包标识;
        (void)需要显卡;
        输出 = 分片计划{};

        //套件索引
        std::unordered_map<std::string, std::size_t> 套件索引;
        for (std::size_t 序号 = 0; 序号 < 套件表.size(); ++序号)
            套件索引[套件表[序号].名称] = 序号;

        //本包已选用例（套件 → 用例集合）
        std::unordered_map<std::string, std::unordered_set<std::string>> 已选;
        std::size_t 已选用例数 = 0;
        for (const std::string& 全名 : 选中用例)
        {
            const std::size_t 点 = 全名.find('.');
            //无分隔点或非本包套件
            if (点 == std::string::npos)
                continue;
            const std::string 套件 = 全名.substr(0, 点);
            if (套件索引.find(套件) == 套件索引.end())
                continue;
            已选[套件].insert(全名.substr(点 + 1));
            ++已选用例数;
        }

        //过滤串无法与分层求交，同时使用会静默跑错集合
        if (!过滤串覆盖.empty() && 配置.tier != "all")
        {
            错误 = "分层（tier）与 --filter 不能同时使用";
            return false;
        }

        //—— 快慢分层筛选 ——
        //slow 但未配置慢层清单：视为空层，直接跳过（空计划由调用方处理）
        if (配置.tier == "slow" && 配置.slow_suites.empty())
        {
            输出.说明 = "分层 slow：未配置慢层套件，跳过";
            return true;
        }
        //fast / slow：按慢层清单过滤已选套件
        std::unordered_set<std::string> 分层保留;
        const bool 分层过滤 = 配置.tier == "fast" || 配置.tier == "slow";
        if (分层过滤)
        {
            for (const auto& 项 : 已选)
            {
                bool 慢层 = false;
                for (const std::string& 规则 : 配置.slow_suites)
                {
                    if (套件匹配(项.first, 规则))
                    {
                        慢层 = true;
                        break;
                    }
                }
                const bool 保留 = 配置.tier == "fast" ? !慢层 : 慢层;
                if (保留)
                    分层保留.insert(项.first);
            }

            //重建已选与计数
            std::unordered_map<std::string, std::unordered_set<std::string>> 新已选;
            std::size_t 新计数 = 0;
            for (auto& 项 : 已选)
            {
                if (分层保留.count(项.first) == 0)
                    continue;
                新计数 += 项.second.size();
                新已选.emplace(项.first, std::move(项.second));
            }
            已选 = std::move(新已选);
            已选用例数 = 新计数;

            //分层后没有任何可执行用例
            if (已选.empty())
            {
                输出.说明 = "分层 " + 配置.tier + "：没有任何可执行用例";
                return true;
            }
        }

        const double 缺省 = 默认权重(权重);
        //分层过滤时，显式分组只允许运行分层保留的套件
        const std::unordered_set<std::string>* 仅限套件 = 分层过滤 ? &分层保留 : nullptr;

        //按当前已选（含分层与 include/exclude 过滤）生成过滤串
        auto 已选过滤串 = [&]()
        {
            std::vector<std::string> 片段;
            for (const 套件清单项& 套件 : 套件表)
            {
                const auto 选 = 已选.find(套件.名称);
                if (选 == 已选.end() || !套件通过(配置, 套件.名称))
                    continue;
                //整套件全选压缩
                if (选->second.size() >= 套件.用例.size())
                {
                    片段.push_back(套件.名称 + ".*");
                    continue;
                }
                //部分勾选逐条列出
                for (const std::string& 用例名 : 套件.用例)
                {
                    if (选->second.count(用例名) != 0)
                        片段.push_back(套件.名称 + "." + 用例名);
                }
            }
            return 过滤片段_连接(片段);
        };

        //显式分组优先（其本身就是过滤组合，可用于过滤串模式）
        if (配置.split == "explicit")
        {
            if (!构建显式分组(套件表, 已选, 权重, 缺省, 配置, 仅限套件, 输出, 错误))
                return false;
            拆分过长分片(输出, 8000);
            return true;
        }

        //过滤串模式：保持原样透传，单进程
        if (!过滤串覆盖.empty())
        {
            分片 片;
            片.过滤串 = 过滤串覆盖;
            for (const 套件清单项& 套件 : 套件表)
            {
                //已选为空时覆盖全部套件，否则只列已选套件
                if (已选.empty() || 已选.find(套件.名称) != 已选.end())
                {
                    片.套件.push_back(套件.名称);
                    片.估算秒 += 取权重(权重, 套件.名称, 缺省);
                }
            }
            片.用例数 = static_cast<int>(已选用例数);
            输出.分片表.push_back(std::move(片));
            输出.说明 = "过滤串模式：单进程";
            return true;
        }

        //没有选中任何用例
        if (已选.empty())
        {
            错误 = "没有选中任何用例";
            return false;
        }

        //单进程
        if (配置.split == "none" || 配置.jobs <= 1)
        {
            分片 片;
            片.过滤串 = 已选过滤串();
            for (const 套件清单项& 套件 : 套件表)
            {
                const auto 命中 = 已选.find(套件.名称);
                if (命中 == 已选.end() || !套件通过(配置, 套件.名称))
                    continue;
                片.套件.push_back(套件.名称);
                片.估算秒 += 取权重(权重, 套件.名称, 缺省);
            }
            片.用例数 = static_cast<int>(已选用例数);
            输出.分片表.push_back(std::move(片));
            输出.说明 = "单进程";
            return true;
        }

        //套件拆分
        if (配置.split == "suite")
        {
            std::vector<std::string> 候选;
            for (const 套件清单项& 套件 : 套件表)
            {
                if (已选.find(套件.名称) == 已选.end())
                    continue;
                if (!套件通过(配置, 套件.名称))
                    continue;
                候选.push_back(套件.名称);
            }
            //过滤后无可用套件
            if (候选.empty())
            {
                错误 = "include/exclude 过滤后没有可用套件";
                return false;
            }

            const int 分片数 = (std::min)(配置.jobs, static_cast<int>(候选.size()));
            std::vector<std::vector<std::string>> 分片套件(static_cast<std::size_t>(分片数));
            std::vector<double> 负载(static_cast<std::size_t>(分片数), 0.0);
            if (配置.weighted)
            {
                //按权重降序，逐个放入当前负载最小的分片
                std::vector<std::string> 排序 = 候选;
                std::stable_sort(排序.begin(), 排序.end(),
                    [&](const std::string& 左, const std::string& 右)
                    {
                        return 取权重(权重, 左, 缺省) > 取权重(权重, 右, 缺省);
                    });
                for (const std::string& 套件 : 排序)
                {
                    std::size_t 最小 = 0;
                    for (std::size_t i = 1; i < 负载.size(); ++i)
                    {
                        if (负载[i] < 负载[最小])
                            最小 = i;
                    }
                    分片套件[最小].push_back(套件);
                    负载[最小] += 取权重(权重, 套件, 缺省);
                }
            }
            else
            {
                //轮转
                for (std::size_t i = 0; i < 候选.size(); ++i)
                {
                    const std::size_t 槽 = i % 分片套件.size();
                    分片套件[槽].push_back(候选[i]);
                    负载[槽] += 取权重(权重, 候选[i], 缺省);
                }
            }

            //生成分片
            for (std::size_t 槽 = 0; 槽 < 分片套件.size(); ++槽)
            {
                if (分片套件[槽].empty())
                    continue;
                分片 片;
                片.套件 = 分片套件[槽];
                片.估算秒 = 负载[槽];
                std::vector<std::string> 片段;
                for (const std::string& 套件 : 片.套件)
                {
                    const auto 选 = 已选.find(套件);
                    const 套件清单项& 原始 = 套件表[套件索引[套件]];
                    //整套件全选压缩
                    if (选 != 已选.end() && 选->second.size() >= 原始.用例.size())
                    {
                        片段.push_back(套件 + ".*");
                        片.用例数 += static_cast<int>(选->second.size());
                        continue;
                    }
                    //部分勾选逐条列出
                    for (const std::string& 用例名 : 原始.用例)
                    {
                        if (选 != 已选.end() && 选->second.count(用例名) != 0)
                        {
                            片段.push_back(套件 + "." + 用例名);
                            片.用例数 += 1;
                        }
                    }
                }
                片.过滤串 = 过滤片段_连接(片段);
                输出.分片表.push_back(std::move(片));
            }

            输出.说明 = "套件 " + std::to_string(候选.size()) + " 个 → "
                + std::to_string(输出.分片表.size()) + " 片（"
                + (配置.weighted ? "加权" : "轮转") + "）";
            拆分过长分片(输出, 8000);
            return true;
        }

        //按用例数量均衡的套件拆分
        //说明：gtest 在 Windows 下通过 ANSI 命令行取过滤串，中文用例名无法可靠匹配，
        //      因此 case 模式仍以「套件」为最小分片单位，只把均衡依据换成用例数
        if (配置.split == "case")
        {
            std::vector<std::string> 候选;
            for (const 套件清单项& 套件 : 套件表)
            {
                if (已选.find(套件.名称) == 已选.end())
                    continue;
                if (!套件通过(配置, 套件.名称))
                    continue;
                候选.push_back(套件.名称);
            }
            //过滤后无可用套件
            if (候选.empty())
            {
                错误 = "include/exclude 过滤后没有可用套件";
                return false;
            }

            const int 分片数 = (std::min)(配置.jobs, static_cast<int>(候选.size()));
            std::vector<std::vector<std::string>> 分片套件(static_cast<std::size_t>(分片数));
            std::vector<int> 负载(static_cast<std::size_t>(分片数), 0);

            //按已选用例数降序，逐个放入当前负载最小的分片
            std::vector<std::string> 排序 = 候选;
            std::stable_sort(排序.begin(), 排序.end(),
                [&](const std::string& 左, const std::string& 右)
                {
                    return 已选.at(左).size() > 已选.at(右).size();
                });
            for (const std::string& 套件 : 排序)
            {
                std::size_t 最小 = 0;
                for (std::size_t i = 1; i < 负载.size(); ++i)
                {
                    if (负载[i] < 负载[最小])
                        最小 = i;
                }
                分片套件[最小].push_back(套件);
                负载[最小] += static_cast<int>(已选.at(套件).size());
            }

            //生成分片（与套件拆分相同的过滤串规则）
            for (std::size_t 槽 = 0; 槽 < 分片套件.size(); ++槽)
            {
                if (分片套件[槽].empty())
                    continue;
                分片 片;
                片.套件 = 分片套件[槽];
                std::vector<std::string> 片段;
                for (const std::string& 套件 : 片.套件)
                {
                    const auto 选 = 已选.find(套件);
                    const 套件清单项& 原始 = 套件表[套件索引[套件]];
                    片.估算秒 += 取权重(权重, 套件, 缺省);
                    //整套件全选压缩
                    if (选 != 已选.end() && 选->second.size() >= 原始.用例.size())
                    {
                        片段.push_back(套件 + ".*");
                        片.用例数 += static_cast<int>(选->second.size());
                        continue;
                    }
                    //部分勾选逐条列出
                    for (const std::string& 用例名 : 原始.用例)
                    {
                        if (选 != 已选.end() && 选->second.count(用例名) != 0)
                        {
                            片段.push_back(套件 + "." + 用例名);
                            片.用例数 += 1;
                        }
                    }
                }
                片.过滤串 = 过滤片段_连接(片段);
                输出.分片表.push_back(std::move(片));
            }

            输出.说明 = "按用例数均衡：套件 " + std::to_string(候选.size()) + " 个 → "
                + std::to_string(输出.分片表.size()) + " 片";
            拆分过长分片(输出, 8000);
            return true;
        }

        错误 = "未知拆分方式：" + 配置.split;
        return false;
    }

    //—— 套件权重 ——

    bool 权重_读取(const std::filesystem::path& 路径, std::map<std::string, double>& 输出,
        std::string& 错误)
    {
        输出.clear();
        std::error_code 存在错误;
        //文件不存在视为无权重
        if (!std::filesystem::exists(路径, 存在错误))
            return true;

        std::ifstream 流(路径, std::ios::binary);
        //文件打不开
        if (!流.is_open())
        {
            错误 = "无法读取套件权重文件";
            return false;
        }
        const nlohmann::json 根 = nlohmann::json::parse(流, nullptr, false);
        //格式损坏视为无权重
        if (根.is_discarded() || !根.is_object())
            return true;
        for (const auto& 项 : 根.items())
        {
            //只收正数
            if (!项.value().is_number())
                continue;
            const double 值 = 项.value().get<double>();
            if (值 > 0.0)
                输出[项.key()] = 值;
        }
        return true;
    }

    bool 权重_合并写回(const std::filesystem::path& 路径,
        const std::map<std::string, double>& 本次, std::string& 错误)
    {
        //先读历史
        std::map<std::string, double> 合并;
        std::string 读取错误;
        if (!权重_读取(路径, 合并, 读取错误))
            合并.clear();

        //逐项取最小值（并发时耗时会虚高，取小值逐渐逼近真实成本）
        for (const auto& 项 : 本次)
        {
            const auto 命中 = 合并.find(项.first);
            if (命中 == 合并.end())
                合并[项.first] = 项.second;
            else
                命中->second = (std::min)(命中->second, 项.second);
        }
        //没有可写内容
        if (合并.empty())
            return true;

        //确保目录存在
        std::error_code 目录错误;
        const std::filesystem::path 目录 = 路径.parent_path();
        if (!目录.empty())
            std::filesystem::create_directories(目录, 目录错误);
        if (目录错误)
        {
            错误 = "创建权重目录失败：" + 目录错误.message();
            return false;
        }

        nlohmann::json 根 = nlohmann::json::object();
        for (const auto& 项 : 合并)
            根[项.first] = 项.second;

        std::ofstream 流(路径, std::ios::binary | std::ios::trunc);
        //文件打不开
        if (!流.is_open())
        {
            错误 = "无法写入套件权重文件";
            return false;
        }
        流 << 根.dump(2);
        //写入失败
        if (!流.good())
        {
            错误 = "写入套件权重文件失败";
            return false;
        }
        return true;
    }

    //—— 进程配额 ——

    进程配额::进程配额(int 上限)
        : 上限_((std::max)(1, 上限))
    {
    }

    进程配额::~进程配额(void)
    {
        std::lock_guard<std::mutex> 锁(锁_);
        条件_.notify_all();
    }

    bool 进程配额::获取(const std::atomic<bool>* 停止标志)
    {
        std::unique_lock<std::mutex> 锁(锁_);
        for (;;)
        {
            //停止优先
            if (停止标志 != nullptr && 停止标志->load())
                return false;
            //有空余名额
            if (已用_ < 上限_)
                break;
            //短等待，保证停止标志置位后能及时退出
            条件_.wait_for(锁, std::chrono::milliseconds(100));
        }
        ++已用_;
        return true;
    }

    void 进程配额::释放(void)
    {
        {
            std::lock_guard<std::mutex> 锁(锁_);
            if (已用_ > 0)
                --已用_;
        }
        条件_.notify_one();
    }
}
