# Silver Tester · 独立测试编排平台

> 组织：`Silver-Era`　仓库：`Silver-Tester`　默认分支：`main`

SilverTester 是脱离游戏/渲染工程的**独立测试宿主**，自建 SDL3 + Vulkan + Dear ImGui 窗口，用于选择、并行调度、运行并汇总引擎各层测试用例。渲染核心不再向测试器提供任何 UI 集成通道。

---

## 一、能力

- **多测试包管理**：`packages/*.json` 描述各层测试可执行文件、工作目录、超时、是否需要 GPU、源码根与用例源码目录。
- **选择界面**：按包 / 套件 / 用例三级勾选，支持「只选此项 / 全选此项 / 清空此项」右键菜单；全不选拒绝启动。
- **分片执行**：测试运行器按时间片执行（每帧约 8ms 后让出主线程渲染），保持界面不冻结。
- **并行调度**：按耗时 LPT 分片、多进程并发；`needs_gpu` 包串行独占。
- **结果解析与报告**：解析 gtest 输出，生成运行记录与测试报告。
- **源码追踪**：根据用例名回溯到源码位置，提供用例源码索引。
- **双界面**：图形操作界面与命令行选择菜单。

---

## 二、目录结构

```text
Silver-Tester/
├── CMakeLists.txt
├── CMakePresets.json
├── cmake/
├── external/               # SDL3 等依赖
├── packages/               # 测试包定义
│   ├── Foundation.json
│   ├── System.json
│   └── Renderer.json
└── src/
    ├── 主程序.cpp               # 入口
    ├── 图形操作界面.cpp/.h      # ImGui 主界面
    ├── 测试界面.cpp/.h          # 测试执行界面
    ├── 控制台选择菜单.cpp/.h    # 终端选择菜单
    ├── 测试运行器.cpp/.h        # 分片执行核心
    ├── 并行调度.cpp/.h          # 多进程并行
    ├── 并行配置.h
    ├── 测试包.cpp/.h            # 包定义解析
    ├── 测试层级状态.cpp/.h
    ├── 测试选择模型.cpp/.h
    ├── 测试报告.cpp/.h
    ├── 结果解析.cpp/.h          # gtest 输出解析
    ├── 进程执行.cpp/.h
    ├── 运行记录.cpp/.h          # 运行记录与持久化
    ├── 源码追踪.cpp/.h
    ├── 用例源码索引.cpp/.h
    ├── 测试器设置.cpp/.h
    ├── 退出等待判定.h
    └── 编码.cpp/.h              # 控制台编码处理
```

---

## 三、测试包定义

`packages/*.json` 关键字段：

| 字段 | 含义 |
| --- | --- |
| `executable` | 测试可执行文件路径（相对 packages 目录） |
| `working_directory` | 运行工作目录 |
| `timeout_ms` | 单个包超时 |
| `needs_gpu` | 是否需要独占 GPU（串行执行） |
| `args` | 附加参数 |
| `tests_src` / `source_roots` | 用例源码目录与源码根，用于源码追踪 |

当前登记：`Foundation`、`System`、`Renderer` 三个包，分别对应引擎三层测试工程。

---

## 四、构建

```powershell
cmake --preset x64-Debug
cmake --build --preset build-Debug
```

或：

```powershell
cmake -S . -B out/build/x64-Release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/build/x64-Release
```

产物：`SilverTester.exe`。

---

## 五、使用前置

- 对应测试包的可执行文件已构建（引擎三层测试工程）。
- `packages/*.json` 中的相对路径与实际工作区布局一致。

---

## 六、相关仓库

- 引擎总仓：https://github.com/Silver-Era/Silver-Engine
- 渲染层：https://github.com/yuxingyuzhong/SilverEra-Renderer