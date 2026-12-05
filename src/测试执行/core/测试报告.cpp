//测试报告 —— 实现（JUnit XML / HTML 摘要）
#include "测试报告.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //XML 文本转义
        std::string xml转义(const std::string& 文本)
        {
            std::string 结果;
            结果.reserve(文本.size() + 16);
            for (const char 字符 : 文本)
            {
                if (字符 == '&')
                    结果 += "&amp;";
                else if (字符 == '<')
                    结果 += "&lt;";
                else if (字符 == '>')
                    结果 += "&gt;";
                else if (字符 == '"')
                    结果 += "&quot;";
                else if (字符 == '\'')
                    结果 += "&apos;";
                else
                    结果 += 字符;
            }
            return 结果;
        }

        //HTML 文本转义
        std::string html转义(const std::string& 文本)
        {
            std::string 结果;
            结果.reserve(文本.size() + 16);
            for (const char 字符 : 文本)
            {
                if (字符 == '&')
                    结果 += "&amp;";
                else if (字符 == '<')
                    结果 += "&lt;";
                else if (字符 == '>')
                    结果 += "&gt;";
                else if (字符 == '"')
                    结果 += "&quot;";
                else
                    结果 += 字符;
            }
            return 结果;
        }

        //秒转文本（保留三位小数）
        std::string 秒文本(int64_t 毫秒)
        {
            std::ostringstream 流;
            流.setf(std::ios::fixed);
            流.precision(3);
            流 << static_cast<double>(毫秒) / 1000.0;
            return 流.str();
        }

        //把用例按套件分组（保持出现顺序）
        std::vector<std::pair<std::string, std::vector<const Case_Result*>>> 按套件分组(
            const std::vector<Case_Result>& 用例表)
        {
            std::vector<std::pair<std::string, std::vector<const Case_Result*>>> 分组;
            std::map<std::string, std::size_t> 索引;
            for (const Case_Result& 用例 : 用例表)
            {
                auto 命中 = 索引.find(用例.suite);
                //新套件
                if (命中 == 索引.end())
                {
                    索引[用例.suite] = 分组.size();
                    分组.push_back({ 用例.suite, {} });
                    命中 = 索引.find(用例.suite);
                }
                分组[命中->second].second.push_back(&用例);
            }
            return 分组;
        }
    }

    //写出 JUnit XML
    bool 测试报告_写出JUnit(const 运行记录& 记录, const std::filesystem::path& 路径,
        std::string& 错误)
    {
        const uint64_t 总数 = static_cast<uint64_t>(记录.用例.size());
        uint64_t 失败数 = 0;
        uint64_t 跳过数 = 0;
        for (const Case_Result& 用例 : 记录.用例)
        {
            if (用例.status == Case_Status::Failed)
                ++失败数;
            else if (用例.status == Case_Status::Skipped)
                ++跳过数;
        }

        std::ofstream 流(路径, std::ios::binary | std::ios::trunc);
        //文件打不开
        if (!流.is_open())
        {
            错误 = "无法写入 JUnit 报告";
            return false;
        }

        流 << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
        流 << "<testsuites name=\"SilverTester\" tests=\"" << 总数 << "\" failures=\""
           << 失败数 << "\" skipped=\"" << 跳过数 << "\" time=\""
           << 秒文本(记录.耗时毫秒) << "\">\n";

        for (const auto& 组 : 按套件分组(记录.用例))
        {
            uint64_t 套件失败 = 0;
            uint64_t 套件跳过 = 0;
            int64_t 套件毫秒 = 0;
            for (const Case_Result* 用例 : 组.second)
            {
                if (用例->status == Case_Status::Failed)
                    ++套件失败;
                else if (用例->status == Case_Status::Skipped)
                    ++套件跳过;
                套件毫秒 += 用例->elapsed_ms;
            }
            流 << "  <testsuite name=\"" << xml转义(组.first) << "\" tests=\""
               << 组.second.size() << "\" failures=\"" << 套件失败 << "\" skipped=\""
               << 套件跳过 << "\" time=\"" << 秒文本(套件毫秒) << "\">\n";
            for (const Case_Result* 用例 : 组.second)
            {
                流 << "    <testcase classname=\"" << xml转义(用例->suite) << "\" name=\""
                   << xml转义(用例->name) << "\" time=\"" << 秒文本(用例->elapsed_ms) << "\"";
                //无附加信息时自闭合
                if (用例->status == Case_Status::Passed && 用例->failures.empty())
                {
                    流 << "/>\n";
                    continue;
                }
                流 << ">\n";
                if (用例->status == Case_Status::Skipped)
                    流 << "      <skipped/>\n";
                if (!用例->failures.empty())
                {
                    std::string 明细;
                    for (std::size_t 序号 = 0; 序号 < 用例->failures.size(); ++序号)
                    {
                        if (序号 != 0)
                            明细 += "\n";
                        明细 += 用例->failures[序号];
                    }
                    流 << "      <failure message=\""
                       << xml转义(用例->failures.empty() ? std::string("失败") : 用例->failures.front())
                       << "\">" << xml转义(明细) << "</failure>\n";
                }
                流 << "    </testcase>\n";
            }
            流 << "  </testsuite>\n";
        }
        流 << "</testsuites>\n";

        //写入失败
        if (!流.good())
        {
            错误 = "写入 JUnit 报告失败";
            return false;
        }
        return true;
    }

    //写出 HTML 摘要
    bool 测试报告_写出HTML(const 运行记录& 记录, const std::filesystem::path& 路径,
        std::string& 错误)
    {
        std::ofstream 流(路径, std::ios::binary | std::ios::trunc);
        //文件打不开
        if (!流.is_open())
        {
            错误 = "无法写入 HTML 报告";
            return false;
        }

        const uint64_t 总用例 = static_cast<uint64_t>(记录.用例.size());
        uint64_t 失败数 = 0;
        uint64_t 跳过数 = 0;
        uint64_t 不稳定数 = 0;
        for (const Case_Result& 用例 : 记录.用例)
        {
            if (用例.status == Case_Status::Failed)
                ++失败数;
            else if (用例.status == Case_Status::Skipped)
                ++跳过数;
            if (用例.不稳定)
                ++不稳定数;
        }
        const uint64_t 通过数 = 总用例 - 失败数 - 跳过数;

        流 << "<!DOCTYPE html>\n<html lang=\"zh-CN\">\n<head>\n<meta charset=\"utf-8\">\n";
        流 << "<title>SilverTester 运行报告</title>\n<style>\n";
        流 << "body{margin:0;background:#0b1424;color:#e6f0ff;font-family:system-ui,'Microsoft YaHei',sans-serif}\n";
        流 << ".wrap{max-width:1100px;margin:0 auto;padding:28px 20px 60px}\n";
        流 << "h1{font-size:24px;margin:0 0 6px}.sub{color:#8fa8c8;margin-bottom:22px}\n";
        流 << ".cards{display:flex;gap:14px;flex-wrap:wrap;margin-bottom:24px}\n";
        流 << ".card{flex:1 1 150px;background:#12203a;border:1px solid #2b4a7a;border-radius:10px;padding:14px 16px}\n";
        流 << ".card .v{font-size:26px;font-weight:700}.card .k{color:#8fa8c8;font-size:13px;margin-top:4px}\n";
        流 << ".pass{color:#57e39a}.fail{color:#ff5c7a}.skip{color:#ffd166}.flaky{color:#ffb86b}\n";
        流 << "table{width:100%;border-collapse:collapse;font-size:13px}\n";
        流 << "th,td{text-align:left;padding:8px 10px;border-bottom:1px solid #1e3457;vertical-align:top}\n";
        流 << "th{color:#9fb6d6;font-weight:600;background:#101d33}\n";
        流 << "pre{margin:6px 0 0;white-space:pre-wrap;color:#ffb3c0;font-size:12px}\n";
        流 << "</style>\n</head>\n<body>\n<div class=\"wrap\">\n";
        流 << "<h1>SilverTester 运行报告</h1>\n";
        流 << "<div class=\"sub\">" << html转义(记录.时间) << " · 第 " << 记录.轮号
           << " 轮 · " << 记录.环境.构建配置 << " · " << html转义(记录.环境.主机名)
           << " · 总耗时 " << 秒文本(记录.耗时毫秒) << " s</div>\n";

        流 << "<div class=\"cards\">\n";
        流 << "<div class=\"card\"><div class=\"v\">" << 总用例 << "</div><div class=\"k\">用例</div></div>\n";
        流 << "<div class=\"card\"><div class=\"v pass\">" << 通过数 << "</div><div class=\"k\">通过</div></div>\n";
        流 << "<div class=\"card\"><div class=\"v fail\">" << 失败数 << "</div><div class=\"k\">失败</div></div>\n";
        流 << "<div class=\"card\"><div class=\"v skip\">" << 跳过数 << "</div><div class=\"k\">跳过</div></div>\n";
        流 << "<div class=\"card\"><div class=\"v flaky\">" << 不稳定数 << "</div><div class=\"k\">不稳定</div></div>\n";
        流 << "</div>\n";

        //环境
        if (!记录.环境.包环境集.empty())
        {
            流 << "<h2 style=\"font-size:16px\">测试包版本</h2>\n<table>\n";
            流 << "<tr><th>测试包</th><th>源码仓库</th><th>提交</th></tr>\n";
            for (const 包环境& 包 : 记录.环境.包环境集)
            {
                流 << "<tr><td>" << html转义(包.标识) << "</td><td>"
                   << html转义(包.源码仓库) << "</td><td>"
                   << html转义(包.提交哈希.empty() ? std::string("-") : 包.提交哈希)
                   << "</td></tr>\n";
            }
            流 << "</table>\n";
        }

        //失败明细
        流 << "<h2 style=\"font-size:16px\">失败用例</h2>\n";
        if (失败数 == 0)
            流 << "<p class=\"pass\">本轮没有失败用例</p>\n";
        else
        {
            流 << "<table>\n<tr><th>套件</th><th>用例</th><th>耗时</th><th>失败信息</th></tr>\n";
            for (const Case_Result& 用例 : 记录.用例)
            {
                if (用例.status != Case_Status::Failed)
                    continue;
                流 << "<tr><td>" << html转义(用例.suite) << "</td><td>"
                   << html转义(用例.name) << "</td><td>" << 秒文本(用例.elapsed_ms)
                   << " s</td><td><pre>";
                for (const std::string& 行 : 用例.failures)
                    流 << html转义(行) << "\n";
                流 << "</pre></td></tr>\n";
            }
            流 << "</table>\n";
        }

        //不稳定用例
        if (不稳定数 > 0)
        {
            流 << "<h2 style=\"font-size:16px\">不稳定用例（重试通过）</h2>\n<table>\n";
            流 << "<tr><th>套件</th><th>用例</th><th>耗时</th></tr>\n";
            for (const Case_Result& 用例 : 记录.用例)
            {
                if (!用例.不稳定)
                    continue;
                流 << "<tr><td>" << html转义(用例.suite) << "</td><td>"
                   << html转义(用例.name) << "</td><td>" << 秒文本(用例.elapsed_ms)
                   << " s</td></tr>\n";
            }
            流 << "</table>\n";
        }

        流 << "</div>\n</body>\n</html>\n";

        //写入失败
        if (!流.good())
        {
            错误 = "写入 HTML 报告失败";
            return false;
        }
        return true;
    }
}
