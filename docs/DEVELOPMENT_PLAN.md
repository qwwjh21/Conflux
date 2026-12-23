# Conflux 开发与学习计划

> 两个目标同等重要：做出一个能长期复用的 C++ 并发 / 网络 / IPC 基础库；把 C++ 核心编程真正吃透。
> 原则：不赶进度、不囤概念，每个知识点都落到代码、测试和一次复盘上。

## 1. 每个学习单元的闭环

所有里程碑都拆成 30 分钟到 1.5 小时能讲清、1 到 2 个晚上能做完的小单元，每个单元走同一套流程：

1. **概念（10–15 分钟）**：我讲这个主题的核心规则和常见坑，先问你 2–3 个"猜结果"的问题。
2. **最小实验（20–40 分钟）**：你在 `examples/playground/` 或临时文件里写 20–40 行，亲眼验证 API / 行为 / 编译错误。
3. **写库代码**：我给出接口草案和测试用例，你写核心实现（目标是你写约 70%）。
4. **红到绿**：自己先查测试失败原因；单测全绿后再跑压力测试和 ASAN。
5. **复盘**：你写 `docs/notes/NN-主题.md`（3–10 行：核心结论 / 踩过的坑 / 仍不懂的），我随机追问，确认能用白话说清。
6. **收尾**：更新 README 进度、合并、打 tag，然后进入下一单元。

约定：

- 卡住 30 分钟：我给你提示，不给答案。
- 卡住 60 分钟：我讲思路或给代码骨架，由你补完。
- 平台 API 样板代码（如 Winsock 初始化、IOCP 注册流程）我可以先写骨架并逐行讲。
- 如果你某次更想"我先写一遍你跟着改"，也可以，节奏按你的状态调整。

**背景校准（2026-12-22）**：你有 3.5 年 C++ 开发经验。概念讲解从简，重点放在设计取舍、边界条件、评审与压测；已经熟练的主题可把"最小实验"并入实现；复盘以"能否脱稿讲清机制和坑"为准，不按单元数量论进度。

## 2. 仓库与提交流程

- `main` 始终保持可构建、测试全绿；每个学习单元开一个分支，如 `feat/m1-02-threadpool`，完成后合回 `main`。
- 每完成一个里程碑打 tag：`m0-skeleton`、`m1-core`、`m2-net`、`m3-ipc`。
- 提交信息用 Conventional Commits：`feat(core): add bounded spsc ring`、`test(core): ...`、`docs(plan): ...`、`fix(net): ...`。
- 每个单元收尾时更新 README 的"进度记录"，并写一篇 `docs/notes/NN-topic.md`。
- 合回 `main` 之前由我做一次代码评审（RAII、所有权、并发安全、命名、接口）。

## 3. 里程碑与学习单元

共 20 个单元（M4 选做占 2 个）。状态：`待开始` / `进行中` / `已完成`。

### M0 骨架与工具链（1 单元 · 已完成）

| 状态 | 单元 | 交付物 | C++ 核心 | 验收 |
|---|---|---|---|---|
| 已完成 | 0.1 工具链与 CMake 骨架 | `.gitignore`、`CMakeLists.txt`、`CMakePresets.json`（MSVC Debug/Release）、`cfx_core` 静态库占位、`tests/`（内置 doctest 头文件，无网络依赖）、第一条 smoke test | 编译与链接、翻译单元、头文件与 ODR、`inline` 与匿名命名空间、静态库链接、CMake target 依赖传递（PUBLIC/PRIVATE）、`/W4 /utf-8 /permissive-`、Debug/Release 宏 | `cmake --preset` → `cmake --build` → `ctest` 全绿；Debug、Release 各跑通一次；能说清每个文件为什么在那儿 |

### M1 cfx_core（8 单元）

| 状态 | 单元 | 交付物 | C++ 核心 | 验收 |
|---|---|---|---|---|
| 已完成 | 1.1 RAII 与线程生命周期 | `ScopeGuard`、`JoiningThread`（封装 `std::jthread` + `stop_token`） | RAII、Rule of 0/3/5、move-only 类型、`= delete`、`noexcept`、析构顺序、线程 join/detach 的风险、协作式取消 | 析构自动 join；被移动后的对象析构安全；用 `static_assert` 断言不可拷贝；异常路径也会执行清理 |
| 已完成 | 1.2 阻塞线程池 v1 | `ThreadPool`：互斥队列 + 条件变量 + `std::function` 任务，`submit` 返回 `std::future`，析构时排空并退出 | `thread`/`mutex`/`lock_guard`/`unique_lock`、条件变量与虚假唤醒、`promise`/`packaged_task`/`future`、lambda 捕获与悬垂引用、`std::function` 类型擦除、完美转发 | 并发计数无丢失；任务异常能从 future 重新抛出；析构不丢任务、不死锁；多线程压力测试通过 |
| 已完成 | 1.3a SPSC 无锁环 | `SpscRing<T>`：容量取 2 的幂，head/tail 用原子量，acquire/release 配对 | `std::atomic`、acquire/release/relaxed、happens-before、位掩码取模、false sharing、`alignas(64)` | 单线程满/空/回绕语义正确；跨线程百万次收发无丢失、无重复、保序；Release 压测通过 |
| 待开始 | 1.3b 有界无锁 MPMC 队列 | `MpmcRing<T>`：每槽一个 sequence 的经典算法（Vyukov 风格），`try_push`/`try_pop` | CAS 循环、ABA 问题以及 sequence 如何规避、逐条写出每个内存序的理由、`is_always_lock_free` 断言 | 多生产者多消费者压力测试计数精确、每个生产者内部保序；与 1.2 互斥队列对比吞吐；内存序理由写进笔记 |
| 待开始 | 1.4 定时器 | 单线程 `Timer`：最小堆或时间轮，`add`/`cancel`，回调可投递到线程池 | `steady_clock`/`time_point`、`condition_variable::wait_until`、自定义比较器、`unique_ptr` 所有权、用 generation id 取消、`stop_token` 停止 | 触发顺序与延迟误差在放宽阈值内；取消后不再触发；析构能快速退出 |
| 待开始 | 1.5 对象池（推荐，可缩为选学） | 固定块内存池 + 侵入式空闲链表，`create`/`destroy` | 对象生命周期与存储分离、placement new 与显式析构、`alignas` 与 `std::byte`、严格别名、定制分配的意义 | ASAN 下无泄漏/越界/重复析构；构造与析构次数正确；构造抛异常时对象池状态不变 |
| 待开始 | 1.6 异步日志 | `Logger`：级别 + 可替换 sink（控制台/文件/内存），异步写线程复用 1.3b 的队列，`std::format` 风格格式化，带 `std::source_location` 的宏入口 | 虚函数、虚析构、vtable；接口（运行时多态）与策略（编译期）的取舍；`string_view` 生命周期；变参模板与折叠表达式；`std::format`；函数内 `static`（Meyers 单例）；宏 | 级别过滤正确；多线程写不串行、退出时 flush 干净；替换 sink 不需改调用方代码 |
| 待开始 | 1.7 基准测试工具 | 轻量 `bench` 工具：预热、多次采样、p50/p99、吞吐；对比互斥队列与无锁队列、线程池不同线程数 | 高精度时钟、编译器优化与死代码消除（`DoNotOptimize`）、Release/Debug 差异、测量噪声与统计口径 | 结果可重复；能解释每一列的含义和局限；把"互斥 vs 无锁"的结论写入笔记 |

> M1 收尾可选项：把线程池的任务队列替换为 1.3b 的无锁队列，再测一次。

### M2 cfx_net（6 单元）

| 状态 | 单元 | 交付物 | C++ 核心 | 验收 |
|---|---|---|---|---|
| 待开始 | 2.1 Socket RAII + 阻塞 echo | `UniqueSocket`、Winsock 启动/清理 RAII、阻塞 TCP echo server/client 示例 | 句柄所有权、move-only 类型、Winsock/POSIX 差异与 `#ifdef`、`WSAGetLastError`/errno 到 `std::error_code`、`send`/`recv` 完整读写循环 | 本机 client/server 收发一致；断开与重连不泄漏句柄；析构永不抛异常 |
| 待开始 | 2.2 长度前缀帧与缓冲区 | 帧格式 `[u32 大端长度][payload]`、`FrameDecoder`（处理半包/粘包）、`Buffer` 封装 | 字节序、对象表示与序列化、禁止把 `char*` 强转成结构体指针、`std::span`/`std::byte`/`memcpy`、状态机式解码 | 逐字节喂入能解出帧；多帧粘连一次解出；超长/非法长度被拒绝；边界单测齐全 |
| 待开始 | 2.3 IOCP reactor（Windows 主平台） | `IReactor` 接口 + IOCP 实现（overlapped `WSARecv`/`WSASend`、完成键、`GetQueuedCompletionStatusEx`），最小 echo | 接口与 pimpl、异步 I/O 模型、OVERLAPPED 与缓冲区生命周期、回调函数与对象生命周期、`std::function` 回调表 | 多客户端并发 echo 正确；每个连接对象归属清晰；反复连接/断开后 ASAN 与 CRT 泄漏检查干净 |
| 待开始 | 2.4 epoll 后端（Linux，可延后） | 用同一 `IReactor` 接口实现 epoll 版 | epoll 触发模式与 `EAGAIN`、非阻塞读写、平台抽象的成本 | Linux（WSL/容器/CI）跑通同一套集成测试；没有环境就标注"待 CI"，不阻塞后续单元 |
| 待开始 | 2.5 连接管理与回调投递线程池 | `TcpConnection`（读写缓冲、半关闭、优雅关闭）、IO 线程 + `cfx_core` 线程池、写缓冲高水位背压 | `shared_ptr`/`weak_ptr`/`enable_shared_from_this`、循环引用、异步回调中的生命周期安全、线程归属（IO 线程 vs 工作线程）、背压 | 多客户端压测不崩不泄漏；慢客户端不会无限占内存；关闭与在途回调竞争下安全 |
| 待开始 | 2.6 示例与对比测试 | echo server/client 示例、多客户端压测，对比阻塞版与 reactor 版 | 端到端基准方法、瓶颈定位（I/O 等待 vs 线程调度） | 示例可一键运行；数据可复现；结论写入笔记 |

### M3 cfx_ipc（3 单元）

| 状态 | 单元 | 交付物 | C++ 核心 | 验收 |
|---|---|---|---|---|
| 待开始 | 3.1 共享内存环 | `SharedMemory` RAII（`CreateFileMapping`/`MapViewOfFile` 或 `shm_open`/`mmap`）、复用 1.3a 的 SPSC 环、双进程 ping-pong | 虚拟内存与映射、对齐与 `is_always_lock_free`、跨进程可见性与缓存、命名对象的清理、在共享内存里用 placement new 构造对象 | 两个进程互相 ping-pong 并校验计数；进程异常退出后资源可清理；延迟数据与 TCP 对比 |
| 待开始 | 3.2 命名管道 / socketpair 通道 | Windows 命名管道（先阻塞版）与 POSIX `socketpair`/Unix 域套接字，消息帧复用 2.2 | 句柄抽象的二次泛化、薄平台层的设计、消息边界保持、对端断开检测 | 跨进程双向收发正确；对端退出能检测到；测试不依赖机器名等环境细节 |
| 待开始 | 3.3 通道抽象与 IPC vs TCP 基准 | 轻量 `IChannel` 抽象，ping-pong 对比共享内存 / 管道 / TCP | 抽象的成本（虚函数 vs 模板）、序列化开销、延迟与吞吐的口径 | 三种通道跑同一套测试；给出数据表和"什么场景选哪种"的结论 |

### M4 可选（2 单元）

| 状态 | 单元 | 交付物 | C++ 核心 | 验收 |
|---|---|---|---|---|
| 待开始 | 4.1 统一 `ISession` / 类型擦除 | TCP 与 IPC 收进同一接口；对比虚接口与手写类型擦除 | 运行时多态、类型擦除、对象布局、接口设计取舍 | 同一段示例代码能驱动两种通道；说明两种做法的取舍 |
| 待开始 | 4.2 `cfx_capi` 纯 C 外壳 | `extern "C"` 导出 + 不透明句柄 + 错误码；DLL 导出宏、异常不得越过 C 边界 | C/C++ ABI、名字修饰、链接、跨编译器约束、所有权约定 | 用一个纯 C 源文件编译并成功调用库；错误路径也不抛异常 |

## 4. 贯穿全程的质量线

- **测试分层**：单测（doctest，快、确定、默认进 ctest）；压力测试（独立可执行文件或 ctest label `stress`，线程数/迭代数可配）；基准测试（只在 Release 下跑，独立 target）。
- **工具**：MSVC Debug 配置开 ASAN（`/fsanitize=address`）；MSVC 没有 TSan，涉及内存序的单元以后在 Linux/CI 上用 `-fsanitize=thread` 复验。
- **并发测试习惯**：计数用原子量；时间断言留余量；不用 `sleep` 充当同步；失败时能打印线程数与迭代数以便复现。
- **评审清单**：没有裸 `new`/`delete`；资源只在析构里释放；拷贝/移动与 `noexcept` 写对；锁的范围与顺序明确；接口 `const` 正确；命名符合约定（类型大驼峰，函数/变量/成员小驼峰，`.hpp`/`.cpp` 文件名驼峰）；注释为中文；警告清零。
- **学习笔记**：`docs/notes/` 下每个单元一篇，只写自己的话，不抄文档。

## 5. C++ 核心能力地图

| 主题 | 首次接触 | 深化 |
|---|---|---|
| RAII 与生命周期 | M0 / 1.1 | 1.5 / 2.5 |
| 拷贝/移动语义、Rule of 0/3/5 | 1.1 | 2.1 / 3.1 |
| 模板与泛型编程 | 1.2 | 1.6 / 4.1 |
| Lambda、`std::function`、完美转发 | 1.2 | 2.3 / 2.5 |
| 多线程基础（mutex / 条件变量 / future） | 1.2 | 2.5 |
| 原子操作与内存模型 | 1.3a | 1.3b / 3.1 |
| 无锁数据结构 | 1.3a | 1.3b |
| 对象存储与内存分配 | 1.5 | 3.1 |
| 运行时多态与接口设计 | 1.6 | 2.3 / 4.1 |
| 智能指针与所有权模型 | 2.5 | 3.1 |
| 操作系统 API 与句柄封装 | 2.1 | 3.1 / 3.2 |
| 序列化、字节与对齐 | 2.2 | 3.1 |
| ABI、链接与跨语言边界 | 0.1 | 4.2 |

## 6. 建议节奏

- 每个单元约 1–2 个晚上；每周 1–2 个单元，宁少勿快。
- 每周 1 个单元：M0 + M1 约 2 个月，全部约 4–5 个月。
- 每周 2 个单元：M0 + M1 约 4 周，全部约 2–2.5 个月。
- 每完成一个里程碑停一周做一次"白板复述"：我随机提问，你不看资料讲清核心机制，再决定是否继续。

## 7. 当前状态与下一步

- 环境实测：Windows、VS 2022 Enterprise（MSVC 19.44.35227）、CMake 4.0.3、Ninja 1.12.1、MinGW g++ 13.2.0（备用）；主工具链 MSVC。
- 本地第三方：`third_party/` 下 Boost 1.82、nlohmann/json、doctest v2.4.11；按约定暂不入 git（已在 `.gitignore`），`cfx_core` 不依赖其中任何库。
- 当前处于 **M1**：1.3a 已完成（`docs/notes/03-spsc-ring.md`）；下一步 **1.3b 有界无锁 MPMC 队列**（每槽 sequence 的 Vyukov 风格算法、`try_push`/`try_pop`、CAS 与 ABA、逐条内存序理由、`is_always_lock_free` 断言）。

## 8. 进度记录

- 2026-12-22：制定本计划。
- 2026-12-22：完成 0.1 M0 骨架；MSVC Debug/Release、GCC/Ninja Debug（`-Werror`）均构建与测试通过。
- 2026-12-22：按用户要求去掉 version 占位与 hello 示例；`third_party/` 加入忽略；进入 1.1（ScopeGuard + JoiningThread），接口与测试就位，待实现。
- 2026-12-22：1.1 实现经评审修复（恢复 `JoiningThread.cpp`、补头文件、修语法、`std::invoke`、恢复 `[[nodiscard]]` 与中文契约注释），MSVC Debug/Release 与 GCC `-Werror` 全绿并各连跑 15 次通过；复盘通过，完成并提交（tag `m0-skeleton`、`m1-01-raii`）。
- 2026-12-22：进入 1.2（分支 `feat/m1-02-threadpool`）：`ThreadPool.hpp` 接口草案、`ThreadPool.cpp` 占位、13 个验收测试与笔记 02 就位，待实现。
- 2026-12-22：1.2 实现经评审修复（补齐自包含头文件、去掉 `submit` 类内限定名、成员名 `mMutex` 等统一驼峰、空格缩进、默认构造只调用一次 `hardware_concurrency`、文件名恢复大写 `ThreadPool.hpp/.cpp`），全套验证通过（30/30 用例、98 断言，各配置连跑 15 次）；复盘参考答案初版写入笔记 02，1.2 完成并提交（tag `m1-02-threadpool`）。
- 2026-12-23：1.3a 完成：header-only `SpscRing<T>` + 9 个新用例（39/39 全绿）+ 独立压测 `cfx_spsc_ring_stress`（stress 标签）；MSVC Debug/Release、`/WX`、GCC Debug（`-Werror`）全通过且 Debug/Release 各连跑 15 次；笔记 03 写入契约、内存序理由与三个猜结果答案；已提交（tag `m1-03a-spsc-ring`）。
- 2026-12-23：1.3a 补充：`SpscRing.hpp` 与实例测试改为 C++11 兼容（项目仍 C++20 构建）；GCC `-std=c++11 -Werror` 单独编译运行通过，CMake 新增非 MSVC 的 `cfx_spsc_ring_cxx11_tests` 目标；全部配置重跑 15 次无失败。
