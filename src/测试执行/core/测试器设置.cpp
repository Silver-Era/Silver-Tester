//测试器设置 —— 实现（JSON 配置读写，路径全部按 UTF-8 处理）
#include "测试器设置.h"

//UTF-8 与本地路径互转
#include "编码.h"
//运行时目录（未初始化时的默认记录目录）
#include "运行时目录.h"

//并行配置解析/序列化
#include "并行调度.h"

#include "nlohmann/json.hpp"

#include <fstream>
#include <mutex>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //保护配置路径与内存设置
        std::mutex 全局锁;
        //配置文件路径（空表示尚未初始化）
        std::filesystem::path 配置文件路径;
        //内存中的当前设置
        测试器设置 当前设置;
    }

    //初始化设置模块
    void 设置_初始化(const std::filesystem::path& 配置文件)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        配置文件路径 = 配置文件;
        当前设置 = 测试器设置{};

        std::ifstream 流(配置文件路径, std::ios::binary);
        //没有配置文件使用默认设置
        if (!流.is_open())
            return;
        const nlohmann::json 根 = nlohmann::json::parse(流, nullptr, false);
        //格式损坏忽略配置
        if (根.is_discarded() || !根.is_object())
            return;
        const std::string 记录目录文本 = 根.value("record_dir", std::string{});
        //空路径表示使用默认目录
        if (!记录目录文本.empty())
            当前设置.记录目录 = 编码_utf8到路径(记录目录文本);

        //并行配置（损坏时保留默认设置，不阻塞启动）
        if (根.contains("parallel"))
        {
            std::string 并行错误;
            并行全局 并行;
            if (并行全局_解析(根["parallel"], 并行, 并行错误))
                当前设置.并行 = std::move(并行);
        }
    }

    //默认运行记录目录
    std::filesystem::path 设置_默认记录目录(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        //未初始化时退回运行时目录下的运行记录
        if (配置文件路径.empty())
            return 运行时路径_获取("运行记录");
        return 配置文件路径.parent_path() / 编码_utf8到路径("运行记录");
    }

    //取当前设置
    测试器设置 设置_读取(void)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        return 当前设置;
    }

    //保存设置
    bool 设置_保存(const 测试器设置& 设置, std::string& 错误)
    {
        std::lock_guard<std::mutex> 锁(全局锁);
        //未初始化无法保存
        if (配置文件路径.empty())
        {
            错误 = "设置模块尚未初始化";
            return false;
        }

        nlohmann::json 根;
        根["record_dir"] = 编码_路径到utf8(设置.记录目录);
        根["parallel"] = 并行全局_序列化(设置.并行);

        std::ofstream 流(配置文件路径, std::ios::binary | std::ios::trunc);
        //文件打不开
        if (!流.is_open())
        {
            错误 = "无法写入测试器配置：" + 编码_路径到utf8(配置文件路径);
            return false;
        }
        流 << 根.dump(2);
        //写入失败
        if (!流.good())
        {
            错误 = "写入测试器配置失败";
            return false;
        }

        当前设置 = 设置;
        return true;
    }
}
