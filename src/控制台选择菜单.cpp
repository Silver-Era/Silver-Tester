//控制台选择菜单 —— 实现（编号列表 + 输入解析 + 勾选应用）
#include "控制台选择菜单.h"

#include <iostream>


//银测命名空间
namespace 银测
{
    //运行控制台选择菜单
    void 控制台选择菜单_运行(Test_Selection_Model& 模型, std::string& 过滤串)
    {
        const std::vector<Suite_Entry>& 套件表 = 模型.suite_table_get();

        //打印标题与编号列表
        std::cout << "===== 测试模块选择（控制台）=====" << std::endl;
        for (std::size_t i = 0; i < 套件表.size(); ++i)
            std::cout << "  " << (i + 1) << ") " << 套件表[i].name
                << "（" << 套件表[i].case_list.size() << " 个用例）" << std::endl;
        std::cout << "请输入要测试的编号（如 1,3-5），或输入 all 全选；直接回车表示全跑：" << std::endl;

        //最多接受三次非法输入，其后兜底全跑
        for (int 尝试 = 0; 尝试 < 3; ++尝试)
        {
            std::string 输入;
            //输入流结束（管道 / 重定向）时按全选处理
            if (!std::getline(std::cin, 输入))
            {
                模型.all_check();
                过滤串 = 模型.filter_string_build();
                std::cout << "未读到输入，按全选处理。" << std::endl;
                return;
            }

            //空输入：全跑
            if (输入.find_first_not_of(" \t\r\n") == std::string::npos)
            {
                模型.all_check();
                过滤串 = 模型.filter_string_build();
                std::cout << "空输入，按全选处理。" << std::endl;
                return;
            }

            //解析输入，非法则提示后重试
            std::vector<bool> 勾选表;
            if (!解析控制台选择(输入, 套件表.size(), 勾选表))
            {
                std::cout << "输入无法识别，请重新输入（如 1,3-5 或 all）：" << std::endl;
                continue;
            }

            //把解析结果应用到模型
            for (std::size_t i = 0; i < 套件表.size(); ++i)
                模型.suite_check_set(i, 勾选表[i]);

            过滤串 = 模型.filter_string_build();
            std::cout << "已生成过滤串：" << 过滤串 << std::endl;
            return;
        }

        //多次非法输入：兜底全跑
        模型.all_check();
        过滤串 = 模型.filter_string_build();
    }
}
