//结果解析 —— 声明（gtest 列举文本与控制台输出解析）
#pragma once

#include <string>
#include <vector>


//银测命名空间
namespace 银测
{
    //用例执行状态
    enum class 用例状态
    {
        通过,
        失败,
        跳过
    };

    //套件清单项
    struct 套件清单项
    {
        //套件名
        std::string 名称;
        //该套件下的用例名
        std::vector<std::string> 用例;
    };

    //单条用例结果
    struct 用例结果
    {
        //所属套件
        std::string 套件;
        //用例名
        std::string 名称;
        //执行状态
        用例状态 状态 = 用例状态::通过;
        //耗时（秒）
        double 秒 = 0.0;
        //失败信息（多次断言失败按行拼接）
        std::string 失败信息;
    };

    //解析 --gtest_list_tests 的标准输出
    bool 清单_解析(const std::string& 文本, std::vector<套件清单项>& 输出, std::string& 错误);

    //解析 gtest 运行期的控制台输出
    //说明：不用 --gtest_output=json，因为该路径经窄字符打开，含中文的临时目录会写失败
    bool 控制台_解析(const std::string& 文本, std::vector<用例结果>& 输出, std::string& 错误);
}
