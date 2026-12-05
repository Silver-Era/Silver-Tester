//结果解析 —— 实现（声明见 结果解析.h）
#include "结果解析.h"

#include <cstdlib>
#include <sstream>
#include <utility>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //gtest 行首标记长度（"[ RUN      ] " 等均为 13 字符）
        const size_t 标记长度 = 13;

        //去掉字符串尾部空白
        void 尾部空白_去除(std::string& 文本)
        {
            const size_t 位置 = 文本.find_last_not_of(" \t\r\n");
            //全是空白时清空
            文本.erase(位置 == std::string::npos ? 0 : 位置 + 1);
        }

        //取行尾括号中的毫秒数（形如 "(12 ms)"）
        double 括号_毫秒(const std::string& 行)
        {
            const size_t 左括号 = 行.rfind('(');
            //没有括号视为 0
            if (左括号 == std::string::npos)
                return 0.0;
            const char* 起点 = 行.c_str() + 左括号 + 1;
            return std::strtod(起点, nullptr) / 1000.0;
        }

        //把 "套件.用例" 拆成两段（套件名不含 '.'，故按第一个 '.' 切）
        void 名称_拆分(const std::string& 全名, std::string& 套件, std::string& 用例)
        {
            const size_t 点 = 全名.find('.');
            //没有分隔点时整体作为用例名
            if (点 == std::string::npos)
            {
                套件 = "";
                用例 = 全名;
                return;
            }
            套件 = 全名.substr(0, 点);
            用例 = 全名.substr(点 + 1);
        }

        //判断某行是否以指定 gtest 标记开头
        bool 标记_匹配(const std::string& 行, const char* 标记)
        {
            return 行.rfind(标记, 0) == 0;
        }
    }

    //解析 --gtest_list_tests 的标准输出
    bool 清单_解析(const std::string& 文本, std::vector<套件清单项>& 输出, std::string& 错误)
    {
        输出.clear();
        std::istringstream 输入(文本);
        std::string 行;
        //当前套件下标（用下标而非指针，避免容器扩容失效）
        size_t 当前套件 = static_cast<size_t>(-1);

        while (std::getline(输入, 行))
        {
            //统一去掉行尾回车与空白
            尾部空白_去除(行);
            //空行与注释行跳过
            if (行.empty() || 行[0] == '#')
                continue;

            //顶层且以 '.' 结尾的行是套件
            if (行[0] != ' ' && 行[0] != '\t')
            {
                //不以 '.' 结尾的多为启动提示，跳过
                if (行.back() != '.')
                    continue;
                行.pop_back();
                输出.push_back(套件清单项{行, {}});
                当前套件 = 输出.size() - 1;
                continue;
            }

            //缩进行是用例
            if (当前套件 == static_cast<size_t>(-1))
                continue;
            const size_t 首字符 = 行.find_first_not_of(" \t");
            //全是空白的行跳过
            if (首字符 == std::string::npos)
                continue;
            输出[当前套件].用例.push_back(行.substr(首字符));
        }

        //一个套件都没有视为失败
        if (输出.empty())
        {
            错误 = "未从测试包输出中解析到任何套件";
            return false;
        }
        return true;
    }

    //喂入一行控制台输出
    void 流式控制台解析器::行喂入(const std::string& 原始行)
    {
        std::string 行 = 原始行;
        //去掉行尾回车
        if (!行.empty() && 行.back() == '\r')
            行.pop_back();

        //gtest 汇总行给出总用例数
        if (总数 == 0 && 行.rfind("[==========] Running ", 0) == 0)
        {
            const std::size_t 位置 = 行.find("Running ");
            if (位置 != std::string::npos)
                总数 = std::strtoull(行.c_str() + 位置 + 8, nullptr, 10);
        }

        //新用例开始
        if (标记_匹配(行, "[ RUN      ] "))
        {
            //上一个用例未收尾：说明测试包异常终止
            if (有用例)
            {
                当前.状态 = 用例状态::失败;
                当前.失败信息 = 正文.empty() ? "用例未正常结束" : 正文;
                已完成.push_back(当前);
            }
            名称_拆分(行.substr(标记长度), 当前.套件, 当前.名称);
            当前.状态 = 用例状态::通过;
            当前.秒 = 0.0;
            当前.失败信息.clear();
            正文.clear();
            有用例 = true;
            return;
        }

        //用例通过
        if (标记_匹配(行, "[       OK ] "))
        {
            //只认打开状态下的第一条
            if (有用例)
            {
                当前.状态 = 用例状态::通过;
                当前.秒 = 括号_毫秒(行);
                已完成.push_back(当前);
                有用例 = false;
            }
            return;
        }

        //用例跳过
        if (标记_匹配(行, "[  SKIPPED ] "))
        {
            //只认打开状态下的第一条
            if (有用例)
            {
                当前.状态 = 用例状态::跳过;
                当前.秒 = 括号_毫秒(行);
                已完成.push_back(当前);
                有用例 = false;
            }
            return;
        }

        //用例失败
        if (标记_匹配(行, "[  FAILED  ] "))
        {
            //末尾汇总也会打印同一标记，只有打开状态下的才是本次用例
            if (有用例)
            {
                当前.状态 = 用例状态::失败;
                当前.秒 = 括号_毫秒(行);
                当前.失败信息 = 正文;
                已完成.push_back(当前);
                有用例 = false;
            }
            return;
        }

        //用例打开期间累积正文（失败时作为失败信息）
        if (有用例)
        {
            if (!正文.empty())
                正文 += "\n";
            正文 += 行;
        }
    }

    //取走已完成的用例结果
    std::vector<用例结果> 流式控制台解析器::结果取出(void)
    {
        std::vector<用例结果> 输出;
        输出.swap(已完成);
        return 输出;
    }

    //输出结束收尾
    void 流式控制台解析器::收尾(void)
    {
        //最后一个用例没有结束标记
        if (!有用例)
            return;
        当前.状态 = 用例状态::失败;
        当前.失败信息 = 正文.empty() ? "用例未正常结束" : 正文;
        已完成.push_back(当前);
        有用例 = false;
    }

    //gtest 报告的总用例数
    uint64_t 流式控制台解析器::总数获取(void) const
    {
        return 总数;
    }

    //解析 gtest 运行期的控制台输出
    bool 控制台_解析(const std::string& 文本, std::vector<用例结果>& 输出, std::string& 错误)
    {
        输出.clear();
        std::istringstream 输入(文本);
        std::string 行;
        流式控制台解析器 解析器;
        //逐行喂入
        while (std::getline(输入, 行))
            解析器.行喂入(行);
        解析器.收尾();
        输出 = 解析器.结果取出();

        //一条结果都没有视为解析失败
        if (输出.empty())
        {
            错误 = "未从测试包输出中解析到任何用例结果";
            return false;
        }
        return true;
    }
}
