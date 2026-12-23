#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace cfx {

// 缓存行大小固定取 64 字节：x86-64 / ARM64 主流平台均为 64，且不用
// std::hardware_destructive_interference_size 可避免不同编译器/编译选项下
// 该值不一致导致的 ABI 告警（GCC -Winterference-size）。
// C++11 没有 inline 变量，用匿名底层类型的 enum 代替。
enum : std::size_t { kCacheLineSize = 64 };

// C++17 起用 [[nodiscard]]；C++11 下退化为编译器扩展属性，都不支持时为空。
#if defined(__cplusplus) && __cplusplus >= 201703L
#define CFX_NODISCARD [[nodiscard]]
#elif defined(_MSC_VER)
#define CFX_NODISCARD _Check_return_
#elif defined(__GNUC__)
#define CFX_NODISCARD __attribute__((warn_unused_result))
#else
#define CFX_NODISCARD
#endif

// alignas 是刻意制造缓存行间隔；MSVC 的 C4324（结构因对齐说明符被填充）
// 正是预期效果，在这里局部关闭，不影响调用方的其他告警。
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4324)
#endif

// 单生产者单消费者（SPSC）固定容量无锁环形队列。
//
// 使用约束（违反即数据竞争，属未定义行为）：
//   - 同一时刻最多只有一个线程调用 tryPush（生产者）；
//   - 同一时刻最多只有一个线程调用 tryPop（消费者）；
//   - 生产者与消费者可以是不同线程；
//   - 析构时不得有任何线程正在访问队列（先 join 再析构）。
//
// 容量必须是 2 的幂且 >= 1，不满足时构造抛 std::invalid_argument。
// 实际可用槽位数等于 capacity（不浪费槽位）：head/tail 是单调递增的
// std::size_t 计数器（自然回绕），用 head - tail 表示元素个数，索引取
// idx & (capacity - 1)。空：head == tail；满：head - tail == capacity。
//
// 内存序：
//   - 生产者用 relaxed 读自己的 head、acquire 读 tail（与消费者的 release
//     配对，确保槽位已被消费者读完/析构后才覆盖）；
//   - 生产者构造元素后以 release 发布 head（与消费者的 acquire 配对，
//     确保消费者看到 head 时槽位内容已经可见）；
//   - 消费者用 relaxed 读自己的 tail、acquire 读 head，取出元素并析构后
//     以 release 发布 tail。
//
// 元素在槽位中用 placement new / 显式析构管理：不要求 T 可默认构造，
// 支持 move-only 与非平凡类型。tryPush 构造抛异常时 head 不前进，队列状态
// 保持不变；析构函数会析构队列中尚未取走的元素。
//
// 代码保持 C++11 兼容（项目本身以 C++20 构建）。
//
// 不可拷贝、不可移动。
template <class T>
class SpscRing {
    static_assert(std::is_nothrow_destructible<T>::value,
                  "SpscRing 要求 T 的析构函数不抛异常");

#if defined(ATOMIC_LLONG_LOCK_FREE) && defined(ATOMIC_LONG_LOCK_FREE) && \
    defined(ATOMIC_INT_LOCK_FREE)
    // C++11 没有 std::atomic<T>::is_always_lock_free，用标准库的
    // ATOMIC_*_LOCK_FREE 宏按 size_t 的宽度做编译期检查（2 表示始终无锁）。
    static_assert(
        (sizeof(std::size_t) == sizeof(long long) && ATOMIC_LLONG_LOCK_FREE == 2) ||
            (sizeof(std::size_t) == sizeof(long) && ATOMIC_LONG_LOCK_FREE == 2) ||
            (sizeof(std::size_t) == sizeof(int) && ATOMIC_INT_LOCK_FREE == 2),
        "SpscRing 要求 std::atomic<std::size_t> 始终无锁");
#endif

public:
    using ValueType = T;

    // 容量必须是 2 的幂且 >= 1。
    explicit SpscRing(std::size_t capacity)
        : mCapacity(validateCapacity(capacity))
        , mMask(mCapacity - 1)
    {
        mSlots = AllocatorTraits::allocate(mAllocator, mCapacity);
    }

    ~SpscRing()
    {
        // 约定析构时无并发访问；销毁尚未被取走的元素。
        const std::size_t tail = mTail.load(std::memory_order_relaxed);
        const std::size_t head = mHead.load(std::memory_order_relaxed);
        for (std::size_t index = tail; index != head; ++index)
        {
            (mSlots + (index & mMask))->~T();
        }
        AllocatorTraits::deallocate(mAllocator, mSlots, mCapacity);
    }

    SpscRing(const SpscRing&) = delete;
    SpscRing& operator=(const SpscRing&) = delete;
    SpscRing(SpscRing&&) = delete;
    SpscRing& operator=(SpscRing&&) = delete;

    // 生产者调用：尝试拷贝/移动一个元素入队。
    // 队列满返回 false；元素构造抛异常时异常向外传播且队列不变。
    CFX_NODISCARD bool tryPush(const T& value)
    {
        return pushValue(value);
    }

    CFX_NODISCARD bool tryPush(T&& value)
    {
        return pushValue(std::move(value));
    }

    // 消费者调用：尝试取出队首元素到 out（要求 T 可移动赋值）。
    // 队列空返回 false 且不修改 out；成功返回 true。
    // 若 T 的移动赋值抛异常，槽位与 tail 保持不变（异常向外传播）。
    CFX_NODISCARD bool tryPop(T& out)
    {
        const std::size_t tail = mTail.load(std::memory_order_relaxed);
        const std::size_t head = mHead.load(std::memory_order_acquire);
        if (tail == head)
        {
            return false;
        }

        T* slot = mSlots + (tail & mMask);
        out = std::move(*slot);
        slot->~T();
        mTail.store(tail + 1, std::memory_order_release);
        return true;
    }

    CFX_NODISCARD std::size_t capacity() const noexcept
    {
        return mCapacity;
    }

    // 以下三个查询可在任意线程调用，但并发读写时得到的是某一时刻的近似
    // 快照（两次原子读并非同一时刻），仅在无并发操作时保证精确。
    CFX_NODISCARD bool empty() const noexcept
    {
        return size() == 0;
    }

    CFX_NODISCARD bool full() const noexcept
    {
        return size() == mCapacity;
    }

    CFX_NODISCARD std::size_t size() const noexcept
    {
        // 先读 tail 再读 head：head 单调不减，后读到的 head 不会小于已发布
        // 的 tail，因此 head - tail 不会下溢；tail 读旧时最多偏大，截断到容量。
        const std::size_t tail = mTail.load(std::memory_order_acquire);
        const std::size_t head = mHead.load(std::memory_order_acquire);
        const std::size_t used = head - tail;
        return used > mCapacity ? mCapacity : used;
    }

private:
    using Allocator = std::allocator<T>;
    using AllocatorTraits = std::allocator_traits<Allocator>;

    static std::size_t validateCapacity(std::size_t capacity)
    {
        if (capacity == 0 || (capacity & (capacity - 1)) != 0)
        {
            throw std::invalid_argument(
                "SpscRing capacity must be a power of two and at least 1.");
        }
        return capacity;
    }

    template <class U>
    CFX_NODISCARD bool pushValue(U&& value)
    {
        const std::size_t head = mHead.load(std::memory_order_relaxed);
        const std::size_t tail = mTail.load(std::memory_order_acquire);
        if (head - tail == mCapacity)
        {
            return false;
        }

        // 构造成功后才发布 head；若构造抛异常，head 未变，槽位未视为有效。
        // 槽位始终复用为同类型 T，placement new 后用原表达式访问即可。
        ::new (static_cast<void*>(mSlots + (head & mMask)))
            T(std::forward<U>(value));
        mHead.store(head + 1, std::memory_order_release);
        return true;
    }

    // 生产者写入、消费者读取的单调递增位置；各占一条缓存行避免伪共享。
    alignas(kCacheLineSize) std::atomic<std::size_t> mHead{0};
    alignas(kCacheLineSize) std::atomic<std::size_t> mTail{0};

    std::size_t mCapacity = 0;
    std::size_t mMask = 0;
    T* mSlots = nullptr;
    Allocator mAllocator{};
};

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#undef CFX_NODISCARD

}  // 命名空间 cfx
