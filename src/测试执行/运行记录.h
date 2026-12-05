//运行记录 —— 声明（每轮结果落盘、历史索引与环境快照）
#pragma once

#include "测试包.h"
#include "测试运行记录.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //单个测试包的环境信息
    struct 包环境
    {
        //包标识
        std::string 标识;
        //源码仓库路径（UTF-8）
        std::string 源码仓库;
        //HEAD 提交哈希（空表示未取到）
        std::string 提交哈希;
    };

    //一轮运行的环境快照
    struct 运行环境
    {
        //构建配置（Debug / Release / 未知）
        std::string 构建配置;
        //主机名
        std::string 主机名;
        //各测试包环境
        std::vector<包环境> 包环境集;
    };

    //一轮运行的完整记录
    struct 运行记录
    {
        //记录格式版本
        int 格式版本 = 1;
        //本地时间（YYYY-MM-DD HH:MM:SS）
        std::string 时间;
        //轮次号
        uint64_t 轮号 = 0;
        //本轮总耗时（毫秒）
        int64_t 耗时毫秒 = 0;
        //本轮汇总
        Round_Summary 汇总;
        //本轮用例结果
        std::vector<Case_Result> 用例;
        //包级错误
        std::vector<std::string> 包级错误;
        //环境快照
        运行环境 环境;
    };

    //历史索引项
    struct 运行记录索引项
    {
        //记录文件路径
        std::filesystem::path 路径;
        //时间
        std::string 时间;
        //轮次号
        uint64_t 轮号 = 0;
        //用例总数
        uint64_t 总数 = 0;
        //通过数
        uint64_t 通过 = 0;
        //失败数
        uint64_t 失败 = 0;
        //跳过数
        uint64_t 跳过 = 0;
        //耗时（毫秒）
        int64_t 耗时毫秒 = 0;
    };

    //设置运行记录根目录（缺省为程序目录/运行记录）
    void 运行记录_目录设置(const std::filesystem::path& 目录);

    //取运行记录根目录
    std::filesystem::path 运行记录_目录获取(void);

    //取当前本地时间文本（YYYY-MM-DD HH:MM:SS）
    std::string 运行记录_当前时间(void);

    //采集环境快照（同一源码仓库的提交哈希只取一次）
    void 运行记录_环境采集(const std::vector<测试包>& 包表, 运行环境& 环境);

    //保存一轮记录并追加索引，成功时返回落盘路径
    bool 运行记录_保存(const 运行记录& 记录, std::filesystem::path& 路径, std::string& 错误);

    //读取历史索引（按时间从新到旧）
    bool 运行记录_历史扫描(std::vector<运行记录索引项>& 列表, std::string& 错误);

    //读取单份记录
    bool 运行记录_读取(const std::filesystem::path& 路径, 运行记录& 记录, std::string& 错误);
}
