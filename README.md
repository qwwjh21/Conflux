# Conflux

> 汇流 — 一个自用的 C++ 并发 / 多进程 / TCP 通信基础库。

后续项目直接以库的形式引用它，不再每次重写线程池、无锁队列、Reactor 和进程间通道。

## 定位与原则

- **分层、单向依赖**：`cfx_net`、`cfx_ipc` 只依赖 `cfx_core`，二者互不依赖。
- **core 零依赖、零 I/O**：`cfx_core` 不引入第三方库，不做任何网络/文件操作，纯并发与基础设施。
- **默认静态库**：三个模块默认 `STATIC`。跨 DLL 导出 C++ 类/STL 的 ABI 问题（`/MD` vs `/MT`、`_ITERATOR_DEBUG_LEVEL`、MSVC 小版本）不值得自用场景去踩。
- **DLL 只做纯 C 外壳**：将来若需要给别的语言 / 别的编译器 / 插件热更新使用，再加 `cfx_capi`（`extern "C"` + opaque handle），C++ 实现全部藏在里面。
- **单仓库多 target**：不拆多个 git 仓库，版本天然对齐。

## 模块规划

| target | 类型 | 职责 | 状态 |
|---|---|---|---|
| `cfx_core` | STATIC | 线程/线程池、无锁 MPMC 队列、原子与内存序封装、自旋锁、定时器、日志、对象池 | 进行中（1.3a 完成，下一步 1.3b） |
| `cfx_net` | STATIC | socket RAII、epoll(Linux) / IOCP(Windows) reactor、连接管理、长度前缀帧编解码 | 未开始 |
| `cfx_ipc` | STATIC | 共享内存 + 环形队列、命名管道、socketpair、跨进程消息帧 | 未开始 |
| `cfx_capi` | SHARED | 可选的纯 C ABI 外壳，跨语言/跨编译器调用 | 暂不规划 |

依赖方向：

```
      业务项目 / 测试 / 压测工具
        │                 │
    cfx_net            cfx_ipc
        └───────┬───────┘
            cfx_core
```

## 目录结构（规划）

```
Conflux/
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── include/
│   └── cfx/
│       ├── core/
│       ├── net/
│       └── ipc/
├── src/
│   ├── core/
│   ├── net/
│   └── ipc/
├── examples/
├── tests/
├── bench/
└── cmake/
```

## 路线图

- [x] **M0 骨架**：CMake 顶层 + 目录 + 编译预设，能空跑 `cmake --build`
- [ ] **M1 cfx_core**：`jthread` 封装 → 线程池 → 无锁 MPMC 环形队列（CAS + 缓存行对齐）→ 定时器 → 日志，每项配单测与压测
- [ ] **M2 cfx_net**：阻塞 echo → 单线程 reactor（epoll / IOCP）→ 回调投递线程池 → 帧协议 → 示例 server/client
- [ ] **M3 cfx_ipc**：共享内存环 + 命名管道 + socketpair 通道，TCP 与 IPC 的 ping-pong 延迟对比
- [ ] **M4 可选**：统一 `ISession` 抽象（TCP 与管道同一套接口）；`cfx_capi` 纯 C 外壳

详细的单元拆分、学习重点与协作方式见 [docs/DEVELOPMENT_PLAN.md](docs/DEVELOPMENT_PLAN.md)。

## 技术约定

- 语言标准：C++20
- 构建：CMake ≥ 3.24 + CMakePresets
- 主平台：Windows + MSVC（v143）；兼容 Linux + GCC/Clang，网络层两套 reactor 实现
- 测试：doctest（header-only，轻量）；压测与 benchmark 后续再定
- 第三方依赖：Boost 1.82 与 nlohmann/json 放在 `third_party/` 本地备用（连同 doctest 一起暂不入 git，`third_party/` 已忽略）；`cfx_core` 保持零第三方依赖，不链接 Boost/JSON
- 命名空间：`cfx`；头文件 `include/cfx/<模块>/<name>.hpp`；实现 `src/<模块>/<name>.cpp`
- 命名风格：代码标识符统一**驼峰命名**（`btnOk` 风格）
  - 类型（`class` / `struct` / `enum class` / `using` 别名）用大驼峰：`ThreadPool`、`IReactor`
  - 函数、方法、变量、成员、参数用小驼峰：`submitTask`、`tryPush`、`btnOk`
  - `enum class` 枚举值用大驼峰：`LogLevel::Info`
  - 命名空间保持小写 `cfx`；仅预处理宏用 `CFX_` 全大写下划线
  - 源文件名（`.hpp` / `.cpp`）首字母大写（大驼峰）：`ScopeGuard.hpp`、`JoiningThread.cpp`、`TestThreadPool.cpp`
  - 目录名、CMake target 与选项保持小写（`cfx_core`、`CFX_*`）
- 注释：代码与 CMake 中的注释统一使用中文
- CMake 选项统一 `CFX_` 前缀，如 `CFX_BUILD_TESTS`、`CFX_BUILD_EXAMPLES`、`CFX_BUILD_SHARED`
- 编译告警：`/W4`（MSVC）或 `-Wall -Wextra`（GCC/Clang）

## 进度记录

- 2026-12-22：完成 **M0 骨架**。CMake 顶层与预设、`cfx_core` 静态库、doctest 测试骨架、统一告警接口就位；MSVC Debug/Release 与 GCC/Ninja Debug（`-Werror`）验证通过。`third_party/`（Boost 1.82、nlohmann/json、doctest）按约定不入 git。学习笔记见 `docs/notes/00-m0-cmake.md`。
- 2026-12-22：**M1 / 1.1 完成**。`ScopeGuard`（header-only）与 `JoiningThread`（模板构造在 `JoiningThread.hpp`，非模板成员在 `JoiningThread.cpp`）经评审修复并通过复盘；17/17 用例、57 断言全绿，MSVC Debug/Release 与 GCC/Ninja Debug（`-Werror`）均连跑 15 次无失败。详见 `docs/notes/01-raii-thread.md`。
- 2026-12-22：**M1 / 1.2 阻塞线程池 v1 完成**。`ThreadPool` 经评审修复（补齐头文件、修正 `submit` 定义、成员名统一驼峰、空格缩进、默认线程数只查一次 `hardware_concurrency`、文件名恢复 `ThreadPool.hpp/.cpp`）；30/30 用例、98 断言全绿，MSVC Debug/Release、MSVC `/WX` 与 GCC/Ninja Debug（`-Werror`）均通过并各连跑 15 次无失败；复盘参考答案初版写入 `docs/notes/02-threadpool.md`，已提交。下一步：**1.3a SPSC 无锁环**。
- 2026-12-23：**M1 / 1.3a SPSC 无锁环完成**。新增 header-only `SpscRing<T>`（单调 head/tail 原子计数器、2 的幂容量位掩码、acquire/release 发布/获取、`alignas(64)` 隔离游标、`construct_at`/`destroy_at` 管理非平凡类型、异常安全），9 个新用例（含百万次跨线程收发与生命周期校验），`cfx_core_tests` 共 39/39 用例全绿；独立压测 `cfx_spsc_ring_stress`（label `stress`，可传迭代数与容量）Release 5M 次 PASS、约 28–31 Mops/s（容量 64/1024）。MSVC Debug/Release、MSVC `/WX`、GCC Debug（`-Werror`）均通过，Debug/Release 各连跑 15 次无失败。详见 `docs/notes/03-spsc-ring.md`。
- 2026-12-23：**1.3a 补充（C++11 兼容）**。`SpscRing.hpp` 与 `TestSpscRing.cpp` / `StressSpscRing.cpp` 去掉 C++14/17/20 语法与库设施（placement new + 显式析构、去掉 `[[nodiscard]]` 标注、`enum` 缓存行常量、`::value`、`ATOMIC_*_LOCK_FREE` 编译期断言、测试去数字分隔符/类内 `static inline`/聚合初始化）；项目仍以 C++20 构建。GCC 13.2 以 `-std=c++11 -Werror` 单独编译并通过（新增 ctest 目标 `cfx_spsc_ring_cxx11_tests`，仅非 MSVC 启用）；MSVC Debug/Release、MSVC `/WX`、GCC Debug 全部重跑 15 次无失败。下一步：**1.3b 有界无锁 MPMC 队列**。
