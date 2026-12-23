# 03a · 补习：std::atomic 与 std::allocator&lt;T&gt;（配合 1.3a）

> 一页速查：`SpscRing` 用到的两个标准库工具，只记结论和本代码里的映射。

## 一、std::atomic

**是什么**：包装单个变量，保证 `load` / `store` / 读改写（`fetch_add`、`compare_exchange_*`）在别的线程看来不可分割；并可指定 `memory_order` 控制重排与跨线程可见性。

**两条基本规则**

1. 原子操作只保护**这一个变量**，不会自动保护 `mSlots` 等普通内存；“数据写好对对方可见”靠 **release store → acquire load 配对**（synchronizes-with → happens-before）。
2. 原子对象不可拷贝、不可移动；`seq_cst` 是最强默认值也最贵，SPSC 只需要 `relaxed / acquire / release`。

| 内存序 | 含义 | 在 SpscRing 中的位置 |
|---|---|---|
| `relaxed` | 仅保证本次操作原子，不建立跨线程先后关系 | 读**自己独占写**的计数器；访问槽位元素本身 |
| `acquire`（读） | 读到某次 release 写入的值后，该写入之前的写都可见 | 读对方的 `head` / `tail` |
| `release`（写） | 之前的读写不排到这次写之后，并向 acquire 读发布 | 发布 `head` / `tail` |
| `seq_cst` | 全局单一顺序 | 未使用，SPSC 不需要 |

**代码映射（两次配对）**

```cpp
// 生产者 tryPush
head = mHead.load(relaxed);          // 自己的计数器只有自己写
tail = mTail.load(acquire);          // 配对：消费者的 mTail.store(release)
construct(mSlots[head & mask], v);   // 构造元素
mHead.store(head + 1, release);      // 发布：保证消费者能看到槽位内容

// 消费者 tryPop
tail = mTail.load(relaxed);          // 自己的计数器只有自己写
head = mHead.load(acquire);          // 配对：生产者的 mHead.store(release)
out = move(*slot); slot->~T();       // 取走并析构
mTail.store(tail + 1, release);      // 发布：生产者读完才可覆盖槽位
```

**坑**

- 把 `mHead.store` 改成 `relaxed` 可能“碰巧能跑”，但弱内存序（ARM）或高优化下会读到未写入的槽位，直接 UB。
- 原子量不保证无锁（某些平台内部用锁）；用 `ATOMIC_*_LOCK_FREE == 2` 或 `is_always_lock_free` 断言。
- 1.3b 多写者场景才需要 CAS（`compare_exchange_weak`）+ `acq_rel` + 每槽 sequence 防 ABA；SPSC 用不到。

## 二、std::allocator&lt;T&gt;

**是什么**：标准内存分配器。核心思想是**分配内存与构造对象分离**：`allocate(n)` 只拿一块能放 n 个 `T` 的原始存储（按 `alignof(T)` 对齐），此时没有任何 `T` 对象；`deallocate(p, n)` 只还内存，要求上面已无存活对象。

- 对象的开始/结束：`allocator_traits::construct/destroy`、C++20 `construct_at/destroy_at`，或直接 placement new / `p->~T()`（本库为 C++11 兼容采用后者）。
- `std::allocator_traits<Allocator>` 是统一适配层，便于将来换自定义分配器（内存池、共享内存等）；`mAllocator` 成员让有状态分配器可工作（`std::allocator` 本身是空类）。

**为什么不用 `new T[n]` / `vector<T>`**：`new[]` 会默认构造全部 N 个槽位（要求可默认构造且对象全活着）；`vector` 还有扩容搬移，和固定槽位冲突。allocator 原始存储可以“push 才构造、pop 就析构”，`T` 无需默认构造。

**SpscRing 中的生命周期**

| 位置 | 动作 | 对象状态 |
|---|---|---|
| 构造函数 | `AllocatorTraits::allocate(mAllocator, mCapacity)` | 原始内存，无对象 |
| `tryPush` 成功 | placement new 写入 `mSlots[head & mask]` | 该槽位对象开始生命周期 |
| `tryPop` 成功 | `out = move(*slot); slot->~T();` 再 release tail | 该槽位对象析构，内存仍归队列 |
| 析构函数 | 逐个析构 `[tail, head)`，再 `deallocate` | 对象先死，内存后还 |

**异常与边界**

- push 构造抛异常：`head` 不前进，该槽位不视为对象，队列不变。
- 析构中剩余元素必须先逐个析构再 `deallocate`，否则非平凡类型泄漏。
- 槽位地址固定（不搬移），所以 `spsc` 天然适合共享内存；跨进程使用时注意原子量是否始终无锁、对齐与对象构造位置（3.1 单元）。

## 三、一句话串联

`std::atomic` 管**跨线程的可见性与顺序**（谁先看到什么），`std::allocator<T>` 管**对象何时生、何时死**（哪块内存上是活对象）；`SpscRing` 把两者叠在一起：先 release 发布对象已构造，再 acquire 进入可读状态，pop 析构后 release 通知可复用。代码见 `include/cfx/core/SpscRing.hpp`，单元笔记见 `03-spsc-ring.md`。
