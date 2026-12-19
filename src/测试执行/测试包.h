//测试包 —— 声明（测试包模型与清单读取）
#pragma once

#include "并行配置.h"

#include <filesystem>
#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //测试包构建配置（可执行文件缺失时用于自动编译）
    struct 构建配置
    {
        //构建目录（相对清单目录解析）
        std::filesystem::path 目录;
        //可选：CMake 配置预设（构建目录尚未配置时先执行）
        std::string 配置预设;
        //CMake 构建预设（为空时以构建目录为参数执行 cmake --build）
        std::string 构建预设;
        //可选：构建目标
        std::string 目标;
        //追加到构建命令的额外参数
        std::vector<std::string> 附加参数;
        //构建超时（毫秒，<=0 表示不限）
        int 超时毫秒 = 600000;
    };

    //一个可被调度的测试包（对应一份清单文件）
    struct 测试包
    {
        //包标识（清单 id，用于 --package 筛选）
        std::string 标识;
        //展示名（控制台显示）
        std::string 名称;
        //可执行文件绝对路径
        std::filesystem::path 可执行文件;
        //工作目录绝对路径
        std::filesystem::path 工作目录;
        //单次运行超时（毫秒，<=0 表示不限）
        int 超时毫秒 = 0;
        //是否独占显卡（供后续调度串行化）
        bool 需要显卡 = false;
        //追加到测试包命令行的固定参数
        std::vector<std::string> 附加参数;
        //源码仓库根（空表示由工作目录向上推导）
        std::filesystem::path 源码仓库;
        //源码根（仓库相对路径，层级兜底追踪用）
        std::vector<std::string> 源码根集;
        //测试源码目录（为空表示只做层级兜底）
        std::filesystem::path 测试源码目录;
        //可选追踪覆写清单
        std::filesystem::path 追踪清单;
        //并行执行覆盖（清单 parallel 字段）
        并行覆盖 并行;
        //清单是否提供了 parallel 字段
        bool 有并行配置 = false;
        //构建配置（清单 build 字段）
        构建配置 构建;
        //清单是否提供了 build 字段
        bool 有构建配置 = false;
        //清单文件自身路径
        std::filesystem::path 清单路径;
    };

    //读取一份测试包清单
    bool 测试包_读取(const std::filesystem::path& 清单路径, 测试包& 输出, std::string& 错误);

    //扫描目录下全部清单（按文件名排序，保证顺序稳定）
    std::vector<测试包> 测试包_扫描(const std::filesystem::path& 目录, std::vector<std::string>& 错误集);
}
