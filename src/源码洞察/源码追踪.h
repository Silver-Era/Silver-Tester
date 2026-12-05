//源码追踪 —— 声明（git 变更检测与测试-源码依赖映射）
#pragma once

#include "测试包.h"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>


//银测命名空间
namespace 银测
{
    //单个套件的源码追踪状态
    struct 套件追踪状态
    {
        //关联源码是否发生变更
        bool 可能失效 = false;
        //变更文件（仓库相对路径）
        std::vector<std::string> 变更文件;
    };

    //单个测试包的追踪结果
    struct 包追踪状态
    {
        //包标识
        std::string 包标识;
        //是否启用追踪
        bool 已启用 = false;
        //是否缺少基线
        bool 基线缺失 = false;
        //追踪错误（非致命）
        std::vector<std::string> 错误;
        //包级兜底变更（层级源码或构建文件）
        std::vector<std::string> 包级变更;
        //包级兜底是否命中
        bool 包级失效 = false;
        //套件名 → 追踪状态
        std::unordered_map<std::string, 套件追踪状态> 套件表;
        //套件专属黑名单（兜底时过滤用）
        std::unordered_map<std::string, std::vector<std::string>> 套件排除;
    };

    //扫描全部测试包并刷新结果（同步，供控制台模式使用）
    void 源码追踪_扫描(const std::vector<测试包>& 包表);

    //用上次扫描的包表重新扫描（同步）
    void 源码追踪_重新扫描(void);

    //异步扫描（不阻塞调用线程，供图形界面使用）
    void 源码追踪_扫描_异步(const std::vector<测试包>& 包表);

    //异步重扫
    void 源码追踪_重新扫描_异步(void);

    //是否正在后台扫描
    bool 源码追踪_是否扫描中(void);

    //是否启用了任一包的追踪
    bool 源码追踪_已启用(void);

    //可能失效的套件总数
    std::size_t 源码追踪_失效套件数(void);

    //包级兜底失效的测试包数量
    std::size_t 源码追踪_失效包数(void);

    //尚无基线的测试包数量
    std::size_t 源码追踪_基线缺失包数(void);

    //指定包是否缺少基线
    bool 源码追踪_包基线缺失(const std::string& 包标识);

    //缺少基线的包标识列表
    std::vector<std::string> 源码追踪_基线缺失包列表(void);

    //全部包的追踪状态快照（供界面浏览用）
    std::vector<包追踪状态> 源码追踪_包状态快照(void);

    //查询套件状态（命中时返回 true，并可取变更文件）
    bool 源码追踪_套件状态查询(const std::string& 包标识, const std::string& 套件,
        std::vector<std::string>* 变更文件);

    //运行成功后更新基线
    void 源码追踪_基线更新(const std::vector<std::string>& 成功包标识);

    //消费「基线已更新，需要刷新」标志
    bool 源码追踪_消费待刷新(void);
}
