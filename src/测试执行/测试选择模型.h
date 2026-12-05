//测试选择模型 —— 声明（运行时测试选择，纯逻辑）
#pragma once

#include "测试层级状态.h"

#include <cstddef>
#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //单个用例的选择条目
    struct Case_Entry
    {
        //用例名（不含套件前缀）
        std::string name;
        //用例是否被勾选
        bool checked = true;
        //用例来源的层级
        Test_Layer layer = Test_Layer::Unknown;
    };

    //单个套件的选择条目
    struct Suite_Entry
    {
        //套件名
        std::string name;
        //套件下的用例
        std::vector<Case_Entry> case_list;
        //界面上是否已展开用例列表
        bool expanded = false;
        //套件所属层级（取首个用例的来源）
        Test_Layer layer = Test_Layer::Unknown;
        //套件所属测试包标识
        std::string package;
    };

    //建树数据来源：一个测试包提供的一个套件
    struct Package_Suite
    {
        //测试包标识
        std::string package;
        //套件名
        std::string suite;
        //该套件下的用例名
        std::vector<std::string> cases;
        //所属层级
        Test_Layer layer = Test_Layer::Unknown;
    };

    //测试选择模型
    class Test_Selection_Model
    {
    public:
        //由测试包套件清单建立套件树（全部用例默认勾选）
        void suite_tree_build(const std::vector<Package_Suite>& 来源);

        // —— 查询 ——

        //套件表（只读）
        const std::vector<Suite_Entry>& suite_table_get() const;
        //套件数量
        std::size_t suite_count() const;
        //用例总数
        std::size_t case_count() const;
        //已勾选用例数
        std::size_t checked_case_count() const;
        //套件是否全选
        bool suite_all_checked(std::size_t 套件序号) const;
        //套件是否半选（部分勾选）
        bool suite_half_checked(std::size_t 套件序号) const;
        //套件是否已展开
        bool suite_expanded(std::size_t 套件序号) const;

        // —— 修改 ——

        //设置套件勾选（整组全选或全不选）
        void suite_check_set(std::size_t 套件序号, bool 勾选);
        //设置单个用例勾选
        void case_check_set(std::size_t 套件序号, std::size_t 用例序号, bool 勾选);
        //设置套件展开态
        void suite_expand_set(std::size_t 套件序号, bool 展开);
        //全部勾选
        void all_check();
        //全部清空
        void all_clear();
        //反向勾选
        void check_invert();

        // —— 按层级 ——

        //层级用例总数
        std::size_t layer_case_count(std::size_t 层级) const;
        //层级已勾选用例数
        std::size_t layer_checked_count(std::size_t 层级) const;
        //层级是否全选
        bool layer_all_checked(std::size_t 层级) const;
        //层级是否半选（部分勾选）
        bool layer_half_checked(std::size_t 层级) const;
        //设置层级勾选（整层全选或全不选）
        void layer_check_set(std::size_t 层级, bool 勾选);
        //只勾选该层级（其余层级全部清空）
        void layer_check_only(std::size_t 层级);

        // —— 输出 ——

        //生成 --gtest_filter 过滤串：
        //  全不选返回空串（不再退化为全跑，调用方须自行判定）；
        //  整套件全选压缩为 "套件.*"，部分勾选逐条列为 "套件.用例"；
        //  多条之间用 ':' 连接。
        std::string filter_string_build() const;

        //按勾选结果输出用例全名清单（"套件.用例"）
        std::vector<std::string> selected_cases() const;

    private:
        //套件树
        std::vector<Suite_Entry> suite_table_;
    };

    //解析控制台选择输入：接受 "all" 或 "1,3-5" 形式（编号从 1 开始），
    //结果写入 勾选表（长度等于 套件数）；返回 false 表示输入非法。
    bool 解析控制台选择(const std::string& 输入, std::size_t 套件数, std::vector<bool>& 勾选表);
}
