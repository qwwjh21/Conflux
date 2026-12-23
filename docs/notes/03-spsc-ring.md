# 03 · 1.3a SPSC 无锁环（已完成）

> 状态：已完成（2026-12-23）。`SpscRing<T>` 为 header-only；新增 9 个用例，`cfx_core_tests` 共 39/39 用例全绿；另加独立压测 `cfx_spsc_ring_stress`（ctest 标签 `stress`）。MSVC Debug/Release、MSVC `/WX`、GCC 13.2 Debug（`-Werror`）均通过，Debug/Release 各连跑 15 次无失败。头文件与 SpscRing 用例已改为 C++11 兼容写法，GCC `-std=c++11 -Werror` 单独编译通过（见「C++11 兼容」一节）。

## 文件

1. `include/cfx/core/SpscRing.hpp` —— 全部实现（模板，header-only）
2. `tests/core/TestSpscRing.cpp` —— 9 个用例
3. `tests/core/StressSpscRing.cpp` —— 独立压测：`cfx_spsc_ring_stress [iterations=2000000] [capacity=1024]`
4. `tests/CMakeLists.txt` —— 注册新用例与压测 target（label `stress`）

## 契约

- 容量必须是 2 的幂且 `>= 1`，否则构造抛 `std::invalid_argument`；实际可用槽位数等于容量，不浪费槽位。
- 同一时刻最多一个生产者调 `tryPush`、一个消费者调 `tryPop`；两者可以是不同线程。析构时不得有并发访问。
- 不可拷贝、不可移动。要求 `T` 析构不抛异常；`tryPop(T&)` 要求 `T` 可移动赋值。
- `tryPush(const T&)` / `tryPush(T&&)`：满返回 `false`，成功返回 `true`；元素构造抛异常时异常向外传播且 head 不前进、队列不变。
- `tryPop(T& out)`：空返回 `false` 且不修改 `out`；成功返回 `true`。
- `capacity()` 恒定；`empty()` / `full()` / `size()` 可任意线程调用，但并发读写时只是近似快照，无并发时精确。
- 元素用 `std::allocator<T>` 的原始存储 + `construct_at` / `destroy_at` 管理：不要求 `T` 可默认构造，支持 move-only 与非平凡类型；析构函数会析构尚未取走的元素。

## 实现要点

- **单调计数器**：`mHead`、`mTail` 是 `std::atomic<std::size_t>`，只增不减，自然回绕（无符号差值在容量远小于 2^64 时仍然正确）；槽位索引 `idx & (capacity - 1)`，满：`head - tail == capacity`，空：`head == tail`。
- **内存序配对**：
  - 生产者：`head` 用 relaxed 读（只有生产者写 head）；`tail` 用 acquire 读，与消费者取完元素后的 release 配对，保证不会覆盖消费者还在读/析构的槽位；构造完元素后 `head.store(head + 1, release)`，与消费者的 acquire 配对，发布槽位内容。
  - 消费者：`tail` 用 relaxed 读（只有消费者写 tail）；`head` 用 acquire 读；移动并 `destroy_at` 后 `tail.store(tail + 1, release)`，发布“槽位已空”。
  - `size()` 先读 `tail` 再读 `head`：`head` 单调不减，后读到的 `head` 不会小于已发布的 `tail`，`head - tail` 不会下溢；`tail` 偏旧时结果偏大，截断到容量。
- **缓存行隔离**：`mHead`、`mTail` 各加 `alignas(64)`，避免生产者写 head 与消费者写 tail 落在同一缓存行上互相失效（伪共享）。固定 64 而不用 `std::hardware_destructive_interference_size`，避免 GCC `-Winterference-size` 的 ABI 告警。MSVC 对这类成员对齐会报 C4324，属预期，在头文件内局部 `#pragma warning(push/disable: 4324/pop)`。
- **异常安全**：`tryPush` 先 `construct_at` 再发布 head，构造抛异常时 head 未变、槽位不视为有效；`tryPop` 先移动赋值再 `destroy_at` 再发布 tail，移动赋值抛异常时槽位和 tail 都不动。
- **内存管理**：`std::allocator<T>` 分配原始存储；析构里按 `[tail, head)` 逐个 `destroy_at` 再 `deallocate`。

## 三个“猜结果”问题与答案

1. **单调 head/tail 与回绕**：`head == tail` 为空、`head - tail == N` 为满，这是对的。若让 head/tail 在 `[0, N)` 内回绕，空和满都会表现为 `head == tail`，无法区分；必须浪费一个槽位（容量 N-1）或额外维护计数/标志。单调计数器加容量差判断可以既用满 N 个槽，又用一次减法区分空满。
2. **relaxed 发布 head**：不能保证。`relaxed` 没有任何同步关系，消费者可能先观察到新的 head，再读到槽位里的旧值/未构造内存（数据竞争 + UB），也可能编译器/CPU 重排导致 `mData` 写入晚于 head 更新。生产者必须把 `mHead.store` 改为 `memory_order_release`，消费者对应 `mHead.load` 用 `memory_order_acquire`，通过 synchronizes-with 建立 happens-before，保证 head 可见时之前对槽位的写入也可见。
3. **不加 alignas**：功能上不会错（缓存一致性保证正确性），只是性能问题。`mHead` 和 `mTail` 相邻时，生产者写 head、消费者写 tail 会争抢同一条缓存行的所有权，缓存行在核心间来回失效（伪共享），吞吐显著下降。只有在生产者和消费者确实在不同物理核心上高频更新各自游标时，才值得按缓存行对齐/隔离。

## C++11 兼容（2026-12-23）

头文件与 SpscRing 的两个测试文件改为 C++11 可编译（项目整体仍以 C++20 构建，两种标准下行为等价）：

- `std::construct_at` / `std::destroy_at` → placement new + 显式 `p->~T()`；
- `[[nodiscard]]` → `CFX_NODISCARD`（C++17+ 展开为 `[[nodiscard]]`，C++11 下退化为 GCC `__attribute__((warn_unused_result))` / MSVC `_Check_return_`，头文件末尾 `#undef`）；
- `inline constexpr` 变量 → `enum : std::size_t { kCacheLineSize = 64 }`；
- `std::is_nothrow_destructible_v` → `std::is_nothrow_destructible<T>::value`；
- `std::atomic<size_t>::is_always_lock_free`（C++17）→ 用 `ATOMIC_LLONG/LONG/INT_LOCK_FREE == 2` 按 `size_t` 宽度做 `static_assert`；
- 测试去掉数字分隔符 `1'000'000`（C++14）、类内 `static inline` 成员（改类外定义）、`_v` 变量模板（改 `::value`）、带默认成员初始化器的聚合初始化（`Payload` 补构造函数）；`is_always_lock_free` 改为运行期 `is_lock_free()` 校验。

GCC 13.2 另以 `-std=c++11 -Wall -Wextra -Wpedantic -Werror` 单独编译运行 `TestSpscRing.cpp`（9/9 通过）与 `StressSpscRing.cpp`（PASS）。CMake 在非 MSVC 工具链上新增 `cfx_spsc_ring_cxx11_tests`（`CXX_STANDARD 11`）随 ctest 自动验证；MSVC 没有 C++11 标准开关，不启用该目标。注意点：placement new 复用槽位时对含 `const`/引用成员的 `T` 严格来说需要 C++17 的 `std::launder`，普通类型不受影响。

## 验证

```bash
cmake --preset msvc
cmake --build --preset msvc-debug && ctest --preset msvc-debug --output-on-failure
cmake --build --preset msvc-release && ctest --preset msvc-release --output-on-failure
cmake --build build/msvc-werror --config Release
cmake --build build/gcc-debug && ctest --test-dir build/gcc-debug --output-on-failure
```

手工压测（Release，本机实测，数值仅作基线）：

```text
cfx_spsc_ring_stress 5000000 1024  -> 176.88 ms, 28.27 Mops/s, PASS
cfx_spsc_ring_stress 5000000 1     -> 475.27 ms, 10.52 Mops/s, PASS
cfx_spsc_ring_stress 5000000 64    -> 161.62 ms, 30.94 Mops/s, PASS
```

容量 1 时每次收发都要等对方推进游标，吞吐明显低于容量 64/1024，符合预期。

## 复盘问题（待讨论）

1. 为什么 `head` 用 relaxed 读、`tail` 用 acquire 读是安全的？如果 `tail` 也用 relaxed 会出什么问题？
2. 消费者为什么要在 `destroy_at` 之后才 release 发布 `tail`？如果把 tail 提前发布，对非平凡类型会发生什么？
3. 容量 1 时为什么也能正确工作？`mMask == 0` 时索引、满/空判断分别是什么？
4. `mCapacity - 1` 为什么等价于取模？容量不是 2 的幂时如果直接用 `%` 代替 `&`，设计上会有什么代价？
5. 生产者写 head、消费者写 tail，若二者共用一条缓存行，吞吐会下降的原因是什么？`alignas` 在这里是保证正确性还是性能？
6. 如果把 `SpscRing` 直接放进共享内存让两个进程使用，还需要注意什么？（提示：原子量是否始终无锁、跨进程构造与析构、对齐）
