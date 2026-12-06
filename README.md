    [TT-slow] MISS     [TT-pkg] MISS     [TT-ability] hit # Silver Tester · 独立测试编排平台

> 组织：`Silver-Era`　仓库：`Silver-Tester`　默认分支：`main`

SilverTester 是脱离游戏 / 渲染工程的**独立测试宿主**：自建 SDL3 + Vulkan + Dear ImGui 窗口，用于选择、并行调度、运行并汇总引擎各层测试用例。渲染核心不再向测试器提供任何 UI 集成通道。

---

## 一、能力

| 能力 | 说明 |
| --- | --- |
| 多测试包管理 | `packages/*.json` 描述可执行文件、工作目录、超时、是否需要 GPU、源码根与用例源码目录 |
| 选择界面 | 按包 / 套件 / 用例三级勾选；右键提供「只选此项 / 全选此项 / 清空此项」；全不选拒绝启动 |
| 分片执行 | 每帧执行约 8ms 时间片后让出主线程渲染，界面不冻结 |
| 并行调度 | 按耗时 LPT 分片、多进程并发；`needs_gpu` 包串行独占 |
| 包内并行 | 支持按套件加权并行（Renderer 3 路），允许显卡分片 |
| 快慢分层 | 包定义支持 `slow_suites`，可分层执行慢速套件 |
| 结果解析 | 解析 gtest 输出，生成运行记录与测试报告 |
| 源码追踪 | 按用例名回溯源码位置，提供用例源码索引 |
| 双界面 | 图形操作界面 + 命令行选择菜单 |

---

## 二、目录结构

```text
Silver-Tester/
├── CMakeLists.txt
├── CMakePresets.json
├── cmake/
├── external/               # SDL3 等
├── packages/               # 测试包定义（运行时数据，不纳入版本管理）
└── src/
    ├── 基础/               # 编码、测试运行记录、基础公共头
    │   ├── core/编码.cpp
    │   ├── 基础.h
    │   └── 测试运行记录.h
    ├── 应用/               # 程序入口
    │   └── core/主程序.cpp
    ├── 测试执行/           # 包管理、运行器、并行调度、结果解析、报告
    │   ├── core/并行调度.cpp、测试包.cpp、测试运行器.cpp、结果解析.cpp 等
    │   ├── 并行调度.h、并行配置.h、测试包.h、测试运行器.h
    │   └── 测试执行.h、测试报告.h、结果解析.h、运行记录.h、进程执行.h 等
    ├── 源码洞察/           # 用例 → 源码追踪与索引
    │   ├── core/源码追踪.cpp、用例源码索引.cpp
    │   └── 源码洞察.h、源码追踪.h、用例源码索引.h
    └── 界面/               # 图形界面、控制台菜单、退出判定
        ├── core/图形操作界面.cpp、控制台选择菜单.cpp、测试界面.cpp
        └── 界面.h、图形操作界面.h、控制台选择菜单.h、测试界面.h、退出等待判定.h
```
---

## 三、模块职责

| 模块目录 | 职责 |
| --- | --- |
| `基础/` | 控制台编码、测试运行记录、基础公共头 |
| `应用/` | 程序入口、参数解析、模式选择 |
| `测试执行/` | 测试包读取与校验、分片执行、并行调度（LPT 分片、GPU 包串行、包内 3 路套件加权）、结果解析、运行记录、报告生成、用户设置、三级勾选状态 |
| `源码洞察/` | 用例 → 源码位置追踪、用例源码索引 |
| `界面/` | ImGui 主界面、运行状态与结果展示、控制台选择菜单、关闭时等待运行结束判定 |
---

## 四、测试包定义

`packages/*.json` 关键字段：

| 字段 | 含义 | 当前取值示例 |
| --- | --- | --- |
| `id` | 包标识 | `Foundation` / `System` / `Renderer` |
| `display` | 显示名 | `EngineFoundation 层` |
| `executable` | 测试可执行文件（相对 packages） | `../../SilverEngine/Engine/EngineFoundation/tests/EngineFoundationTests.exe` |
| `working_directory` | 运行目录 | 对应 tests 目录 |
| `timeout_ms` | 单包超时 | Foundation / System `900000`，Renderer `1800000` |
| `needs_gpu` | 是否独占 GPU | Renderer 为 `true`，其余 `false` |
| `args` | 附加参数 | 空 |
| `source_repo` / `tests_src` / `source_roots` | 源码追踪用路径 | 指向 SilverEngine 对应层 |

---

## 五、构建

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

## 六、使用前置

- 对应测试包的可执行文件已构建（引擎三层测试工程）。
- `packages/*.json` 中的相对路径与实际工作区布局一致。
- 渲染包需要可用的 Vulkan 设备；运行时 GPU 包串行，避免争用。

---

## 七、相关仓库

- 引擎总仓：https://github.com/Silver-Era/Silver-Engine
- 渲染层：https://github.com/yuxingyuzhong/SilverEra-Renderer
