# Silver Tester · 独立测试编排平台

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
| 结果解析 | 解析 gtest 输出，生成运行记录与测试报告 |
| 源码追踪 | 按用例名回溯源码位置，提供用例源码索引 |
| 双界面 | 图形操作界面 + 命令行选择菜单 |

---

## 二、目录结构

> 2026-12 已重构为五个模块目录（基础 / 应用 / 测试执行 / 源码洞察 / 界面）；下方为重构前结构，**以 §8.1 为准**。

```text
Silver-Tester/
├── CMakeLists.txt
├── CMakePresets.json
├── cmake/
├── external/               # SDL3 等
├── packages/               # 运行时数据（已加入 .gitignore，不进版本管理）
└── src/
    ├── 主程序.cpp / 主程序入口
    ├── 图形操作界面.cpp/.h
    ├── 测试界面.cpp/.h
    ├── 控制台选择菜单.cpp/.h
    ├── 测试运行器.cpp/.h
    ├── 并行调度.cpp/.h
    ├── 并行配置.h
    ├── 测试包.cpp/.h
    ├── 测试层级状态.cpp/.h
    ├── 测试选择模型.cpp/.h
    ├── 测试报告.cpp/.h
    ├── 结果解析.cpp/.h
    ├── 进程执行.cpp/.h
    ├── 运行记录.cpp/.h
    ├── 源码追踪.cpp/.h
    ├── 用例源码索引.cpp/.h
    ├── 测试器设置.cpp/.h
    ├── 退出等待判定.h
    └── 编码.cpp/.h
```

---

## 三、模块职责

| 模块 | 职责 |
| --- | --- |
| 主程序 | 入口、参数解析、模式选择 |
| 图形操作界面 | ImGui 主界面与布局 |
| 测试界面 | 运行状态、进度与结果展示 |
| 控制台选择菜单 | 无图形环境下的终端选择 |
| 测试运行器 | 分片执行、用例调度、生命周期 |
| 并行调度 | 多进程分片、LPT 分配、GPU 包串行 |
| 并行配置 | 并发度与分片参数 |
| 测试包 | 读取包定义、校验路径 |
| 测试层级状态 | 包 / 套件 / 用例三级勾选状态 |
| 测试选择模型 | 选择集中间层与查询 |
| 结果解析 | gtest 文本解析为结构化结果 |
| 进程执行 | 子进程启动、输出捕获、超时终止 |
| 运行记录 | 历史运行持久化 |
| 测试报告 | 报告生成与导出 |
| 源码追踪 | 用例 → 源码位置 |
| 用例源码索引 | 用例名与源码文件索引 |
| 测试器设置 | 用户设置 |
| 退出等待判定 | 关闭时等待运行结束的判定 |
| 编码 | 控制台编码（UTF-8 / 本地码页） |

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

---

## 八、2026-12 变更

### 8.1 源码按模块分层

原扁平 `src/*.cpp` 已重构为五个模块目录：

```text
src/
├── 基础/          # 编码、测试运行记录、基础公共头
│   ├── core/编码.cpp
│   ├── 基础.h
│   └── 测试运行记录.h
├── 应用/          # 程序入口
│   └── core/主程序.cpp
├── 测试执行/      # 包管理、运行器、并行调度、结果解析、报告
│   ├── core/{并行调度,测试包,测试器设置,测试层级状态,测试报告,
│   │         测试运行器,测试选择模型,结果解析,运行记录,进程执行}.cpp
│   ├── 并行调度.h / 并行配置.h / 测试包.h / 测试器设置.h
│   ├── 测试层级状态.h / 测试执行.h / 测试报告.h / 测试运行器.h
│   ├── 测试选择模型.h / 结果解析.h / 运行记录.h / 进程执行.h
├── 源码洞察/      # 用例 → 源码追踪与索引
│   ├── core/{源码追踪,用例源码索引}.cpp
│   ├── 源码洞察.h / 源码追踪.h / 用例源码索引.h
└── 界面/          # 图形界面、控制台菜单、退出判定
    ├── core/{图形操作界面,控制台选择菜单,测试界面}.cpp
    ├── 图形操作界面.h / 控制台选择菜单.h / 测试界面.h
    ├── 界面.h / 退出等待判定.h
```

### 8.2 包定义改为运行时数据

- `packages/` 已加入 `.gitignore`，**不再纳入版本管理**；新增或修改测试包时在本地放置 JSON 即可。
- 仓库内不再随代码分发包定义，避免路径与工作区强绑定。

### 8.3 调度与界面

- **包内并行**：Renderer 包开启 3 路套件加权并行，允许显卡分片。
- **慢速套件清单**：包定义支持 `slow_suites`，用于快慢分层执行。
- **状态计数**：统一为 `uint64` 并跨轮累计，与结果表保持一致；移除无实际数据的帧计数提示。