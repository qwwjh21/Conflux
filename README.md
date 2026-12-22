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
| `cfx_core` | STATIC | 线程/线程池、无锁 MPMC 队列、原子与内存序封装、自旋锁、定时器、日志、对象池 | 未开始 |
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

- [ ] **M0 骨架**：CMake 顶层 + 目录 + 编译预设，能空跑 `cmake --build`
- [ ] **M1 cfx_core**：`jthread` 封装 → 线程池 → 无锁 MPMC 环形队列（CAS + 缓存行对齐）→ 定时器 → 日志，每项配单测与压测
- [ ] **M2 cfx_net**：阻塞 echo → 单线程 reactor（epoll / IOCP）→ 回调投递线程池 → 帧协议 → 示例 server/client
- [ ] **M3 cfx_ipc**：共享内存环 + 命名管道 + socketpair 通道，TCP 与 IPC 的 ping-pong 延迟对比
- [ ] **M4 可选**：统一 `ISession` 抽象（TCP 与管道同一套接口）；`cfx_capi` 纯 C 外壳

## 技术约定

- 语言标准：C++20
- 构建：CMake ≥ 3.24 + CMakePresets
- 主平台：Windows + MSVC（v143）；兼容 Linux + GCC/Clang，网络层两套 reactor 实现
- 测试：doctest（header-only，轻量）；压测与 benchmark 后续再定
- 命名空间：`cfx`；头文件 `include/cfx/<模块>/<name>.hpp`；实现 `src/<模块>/<name>.cpp`
- CMake 选项统一 `CFX_` 前缀，如 `CFX_BUILD_TESTS`、`CFX_BUILD_EXAMPLES`、`CFX_BUILD_SHARED`
- 编译告警：`/W4`（MSVC）或 `-Wall -Wextra`（GCC/Clang）

## 进度记录

当前处于 M0 之前：仅建立仓库目录与说明文档。后续每完成一个里程碑在此追加记录。
