//进程执行 —— 实现（声明见 进程执行.h）
#include "进程执行.h"

#include "编码.h"

#include <windows.h>

#include <thread>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //按 Windows 命令行规则给单个参数加引号
        std::wstring 参数_引号(const std::wstring& 参数)
        {
            //空参数也要占位
            if (参数.empty())
                return L"\"\"";
            //不含空白与引号时无需加引号
            bool 需引号 = false;
            for (const wchar_t 字符 : 参数)
            {
                if (字符 == L' ' || 字符 == L'\t' || 字符 == L'"')
                {
                    需引号 = true;
                    break;
                }
            }
            if (!需引号)
                return 参数;

            //按 CRT 规则转义反斜杠与引号
            std::wstring 结果 = L"\"";
            size_t 反斜杠数 = 0;
            for (const wchar_t 字符 : 参数)
            {
                //连续反斜杠先累计
                if (字符 == L'\\')
                {
                    ++反斜杠数;
                    continue;
                }
                //引号前的反斜杠要翻倍
                if (字符 == L'"')
                {
                    结果.append(反斜杠数 * 2 + 1, L'\\');
                    结果.push_back(L'"');
                    反斜杠数 = 0;
                    continue;
                }
                //普通字符前原样补回反斜杠
                结果.append(反斜杠数, L'\\');
                反斜杠数 = 0;
                结果.push_back(字符);
            }
            //结尾反斜杠也要翻倍，避免吃掉收尾引号
            结果.append(反斜杠数 * 2, L'\\');
            结果.push_back(L'"');
            return 结果;
        }

        //持续读取管道直到对端关闭
        void 管道_读取(HANDLE 读端, std::string& 输出)
        {
            char 缓冲[4096];
            DWORD 已读 = 0;
            //读空即对端已关闭
            while (::ReadFile(读端, 缓冲, sizeof(缓冲), &已读, nullptr) && 已读 > 0)
                输出.append(缓冲, 已读);
        }

        //关闭句柄（空句柄安全跳过）
        void 句柄_关闭(HANDLE& 句柄)
        {
            if (句柄 != nullptr && 句柄 != INVALID_HANDLE_VALUE)
            {
                ::CloseHandle(句柄);
                句柄 = nullptr;
            }
        }
    }

    //执行一个子进程并捕获其输出
    bool 进程_执行(const std::filesystem::path& 程序,
                   const std::vector<std::string>& 参数,
                   const std::filesystem::path& 工作目录,
                   int 超时毫秒,
                   执行结果& 输出,
                   std::string& 错误)
    {
        //输出结构复位
        输出 = 执行结果{};

        //建立两条可继承管道
        SECURITY_ATTRIBUTES 安全{};
        安全.nLength = sizeof(安全);
        安全.bInheritHandle = TRUE;

        HANDLE 输出读 = nullptr;
        HANDLE 输出写 = nullptr;
        HANDLE 错误读 = nullptr;
        HANDLE 错误写 = nullptr;
        //任一条管道建立失败即退出
        if (!::CreatePipe(&输出读, &输出写, &安全, 0))
        {
            错误 = "创建标准输出管道失败";
            return false;
        }
        if (!::CreatePipe(&错误读, &错误写, &安全, 0))
        {
            句柄_关闭(输出读);
            句柄_关闭(输出写);
            错误 = "创建标准错误管道失败";
            return false;
        }
        //读端不传给子进程
        ::SetHandleInformation(输出读, HANDLE_FLAG_INHERIT, 0);
        ::SetHandleInformation(错误读, HANDLE_FLAG_INHERIT, 0);

        //组装命令行：程序路径 + 逐个参数
        std::wstring 命令行 = 参数_引号(程序.wstring());
        for (const auto& 参数项 : 参数)
            命令行 += L" " + 参数_引号(编码_utf8到宽(参数项));

        //启动信息：隐藏窗口，标准句柄接管道
        STARTUPINFOW 启动{};
        启动.cb = sizeof(启动);
        启动.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        启动.wShowWindow = SW_HIDE;
        启动.hStdOutput = 输出写;
        启动.hStdError = 错误写;
        启动.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);

        //工作目录为空时沿用当前目录
        const std::wstring 工作目录宽 = 工作目录.empty() ? std::wstring() : 工作目录.wstring();

        PROCESS_INFORMATION 进程{};
        const BOOL 成功 = ::CreateProcessW(程序.wstring().c_str(), 命令行.data(),
            nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
            nullptr, 工作目录.empty() ? nullptr : 工作目录宽.c_str(), &启动, &进程);

        //父进程不再需要写端
        句柄_关闭(输出写);
        句柄_关闭(错误写);

        //启动失败：清理并报错
        if (!成功)
        {
            const DWORD 错误码 = ::GetLastError();
            句柄_关闭(输出读);
            句柄_关闭(错误读);
            错误 = "启动测试包失败（错误码 " + std::to_string(错误码) + "）：" + 编码_路径到utf8(程序);
            return false;
        }

        //并发读取两条管道，避免缓冲区写满导致子进程阻塞
        std::thread 输出线程(管道_读取, 输出读, std::ref(输出.标准输出));
        std::thread 错误线程(管道_读取, 错误读, std::ref(输出.标准错误));

        //等待子进程结束（超时则强制终止）
        const DWORD 等待结果 = ::WaitForSingleObject(进程.hProcess,
            超时毫秒 > 0 ? static_cast<DWORD>(超时毫秒) : INFINITE);
        if (等待结果 == WAIT_TIMEOUT)
        {
            输出.超时 = true;
            ::TerminateProcess(进程.hProcess, 1);
            ::WaitForSingleObject(进程.hProcess, 5000);
        }

        //取退出码
        DWORD 退出码 = 1;
        ::GetExitCodeProcess(进程.hProcess, &退出码);
        输出.退出码 = static_cast<int>(退出码);
        //超时统一记为 -1，便于上层区分
        if (输出.超时)
            输出.退出码 = -1;

        //等待读取线程收尾并回收句柄
        输出线程.join();
        错误线程.join();
        句柄_关闭(输出读);
        句柄_关闭(错误读);
        句柄_关闭(进程.hThread);
        句柄_关闭(进程.hProcess);
        return true;
    }
}
