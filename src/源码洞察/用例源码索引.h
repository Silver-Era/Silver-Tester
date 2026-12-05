//用例源码索引 —— 声明（扫描测试源码，登记每个测试用例自身的代码位置与行数）
#pragma once

#include "测试包.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //单个测试用例的源码条目
    struct 用例源码条目
    {
        //所属测试包标识
        std::string 包标识;
        //测试套件名
        std::string 套件;
        //用例名（不含套件前缀）
        std::string 用例;
        //声明该用例的测试宏（TEST / TEST_F / TEST_P ...）
        std::string 宏名;
        //源码文件绝对路径（读取源码用）
        std::filesystem::path 文件路径;
        //源码文件展示路径（相对测试源码目录）
        std::string 显示路径;
        //用例函数起始行（测试宏所在行）
        int 起始行 = 0;
        //用例函数结束行（右花括号所在行）
        int 结束行 = 0;
        //用例函数行数（含首尾）
        int 行数 = 0;
    };

    //条目表快照（后台扫描完成后整体替换，读侧只拿共享指针）
    using 用例源码条目表 = std::shared_ptr<const std::vector<用例源码条目>>;

    //扫描全部测试包的测试源码（同步，供控制台模式使用）
    void 用例源码索引_扫描(const std::vector<测试包>& 包表);

    //异步扫描（不阻塞调用线程，供图形界面使用）
    void 用例源码索引_扫描_异步(const std::vector<测试包>& 包表);

    //用上次扫描的包表重新扫描（异步）
    void 用例源码索引_重新扫描_异步(void);

    //是否正在后台扫描
    bool 用例源码索引_是否扫描中(void);

    //取当前条目表快照（尚未扫描完成时为空表）
    用例源码条目表 用例源码索引_快照(void);

    //读取整个源码文件（按 UTF-8 解码后的逐行文本）
    bool 用例源码_文件读取(const std::filesystem::path& 路径, std::vector<std::string>& 行表);
}
