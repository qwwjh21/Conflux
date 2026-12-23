#include <doctest/doctest.h>

#include <cfx/core/SpscRing.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>

namespace {

// 反复尝试直到成功或超时；成功返回 true，超时返回 false。
template <class Fn>
bool spinUntil(Fn&& fn,
               std::chrono::seconds timeout = std::chrono::seconds(10)) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!fn()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
    }
    return true;
}

struct Tracked {
    static std::atomic<int> liveCount;
    static std::atomic<int> constructCount;
    static std::atomic<int> destructCount;

    static void reset() {
        liveCount = 0;
        constructCount = 0;
        destructCount = 0;
    }

    int value = 0;

    explicit Tracked(int v) : value(v) {
        ++constructCount;
        ++liveCount;
    }

    Tracked(const Tracked& other) : value(other.value) {
        ++constructCount;
        ++liveCount;
    }

    Tracked(Tracked&& other) noexcept : value(other.value) {
        other.value = -1;
        ++constructCount;
        ++liveCount;
    }

    Tracked& operator=(const Tracked& other) = default;

    Tracked& operator=(Tracked&& other) noexcept {
        value = other.value;
        other.value = -1;
        return *this;
    }

    ~Tracked() {
        --liveCount;
        ++destructCount;
    }
};

// C++11 不允许类内 inline 定义静态数据成员，统一在类外定义。
std::atomic<int> Tracked::liveCount{0};
std::atomic<int> Tracked::constructCount{0};
std::atomic<int> Tracked::destructCount{0};

struct ThrowOnCopy {
    static bool throwOnCopy;
    static int liveCount;

    int value = 0;

    explicit ThrowOnCopy(int v) : value(v) {
        ++liveCount;
    }

    ThrowOnCopy(const ThrowOnCopy& other) : value(other.value) {
        // 只让“被拷贝进队列”这一步失败，临时对象的构造不受影响。
        if (throwOnCopy) {
            throw std::runtime_error("copy failed");
        }
        ++liveCount;
    }

    ThrowOnCopy(ThrowOnCopy&& other) noexcept : value(other.value) {
        other.value = -1;
        ++liveCount;
    }

    ThrowOnCopy& operator=(const ThrowOnCopy& other) {
        value = other.value;
        return *this;
    }

    ThrowOnCopy& operator=(ThrowOnCopy&& other) noexcept {
        value = other.value;
        other.value = -1;
        return *this;
    }

    ~ThrowOnCopy() {
        --liveCount;
    }
};

bool ThrowOnCopy::throwOnCopy = false;
int ThrowOnCopy::liveCount = 0;

struct MoveOnly {
    int value = 0;

    explicit MoveOnly(int v) : value(v) {}
    MoveOnly(const MoveOnly&) = delete;
    MoveOnly& operator=(const MoveOnly&) = delete;
    MoveOnly(MoveOnly&&) = default;
    MoveOnly& operator=(MoveOnly&&) = default;
};

static_assert(!std::is_copy_constructible<cfx::SpscRing<int>>::value,
              "SpscRing must not be copy constructible");
static_assert(!std::is_copy_assignable<cfx::SpscRing<int>>::value,
              "SpscRing must not be copy assignable");
static_assert(!std::is_move_constructible<cfx::SpscRing<int>>::value,
              "SpscRing must not be move constructible");
static_assert(!std::is_move_assignable<cfx::SpscRing<int>>::value,
              "SpscRing must not be move assignable");

// 跨线程收发 count 个 uint32，校验无丢失、无重复、严格保序。
void runOrderTest(std::size_t capacity, std::size_t count) {
    cfx::SpscRing<std::uint32_t> ring(capacity);
    bool orderOk = true;
    bool timedOut = false;
    std::size_t received = 0;

    std::thread consumer([&]() {
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (!spinUntil([&]() { return ring.tryPop(value); })) {
                timedOut = true;
                return;
            }
            if (value != static_cast<std::uint32_t>(i)) {
                orderOk = false;
            }
            ++received;
        }
    });

    std::thread producer([&]() {
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint32_t value = static_cast<std::uint32_t>(i);
            if (!spinUntil([&]() { return ring.tryPush(value); })) {
                timedOut = true;
                return;
            }
        }
    });

    producer.join();
    consumer.join();

    CHECK_FALSE(timedOut);
    CHECK(received == count);
    CHECK(orderOk);
    CHECK(ring.empty());
}

}  // 匿名命名空间

TEST_CASE("SpscRing validates capacity and reports it") {
    CHECK_THROWS_AS(cfx::SpscRing<int>(0), std::invalid_argument);
    CHECK_THROWS_AS(cfx::SpscRing<int>(3), std::invalid_argument);
    CHECK_THROWS_AS(cfx::SpscRing<int>(5), std::invalid_argument);
    CHECK_THROWS_AS(cfx::SpscRing<int>(6), std::invalid_argument);
    CHECK_THROWS_AS(cfx::SpscRing<int>(100), std::invalid_argument);
    CHECK_THROWS_AS(cfx::SpscRing<int>(1025), std::invalid_argument);

    cfx::SpscRing<int> one(1);
    cfx::SpscRing<int> four(4);
    cfx::SpscRing<int> big(1024);
    CHECK(one.capacity() == 1);
    CHECK(four.capacity() == 4);
    CHECK(big.capacity() == 1024);

    // C++11 没有编译期 is_always_lock_free，这里做运行期确认。
    std::atomic<std::size_t> probe;
    CHECK(probe.is_lock_free());
}

TEST_CASE("SpscRing starts empty and tracks size, empty and full") {
    cfx::SpscRing<int> ring(4);
    CHECK(ring.empty());
    CHECK_FALSE(ring.full());
    CHECK(ring.size() == 0);

    int out = 42;
    CHECK_FALSE(ring.tryPop(out));
    CHECK(out == 42);

    for (int i = 0; i < 4; ++i) {
        REQUIRE(ring.tryPush(i));
    }
    CHECK(ring.full());
    CHECK_FALSE(ring.empty());
    CHECK(ring.size() == 4);
    CHECK_FALSE(ring.tryPush(4));

    REQUIRE(ring.tryPop(out));
    CHECK(out == 0);
    CHECK_FALSE(ring.full());
    CHECK(ring.size() == 3);
}

TEST_CASE("SpscRing preserves FIFO order across wrap-around") {
    constexpr std::size_t capacity = 4;
    cfx::SpscRing<int> ring(capacity);

    // 成批填满再排空，触发多轮回绕。
    int expected = 0;
    for (int batch = 0; batch < 100; ++batch) {
        for (std::size_t i = 0; i < capacity; ++i) {
            REQUIRE(ring.tryPush(batch * static_cast<int>(capacity) +
                                 static_cast<int>(i)));
        }
        CHECK_FALSE(ring.tryPush(-1));
        for (std::size_t i = 0; i < capacity; ++i) {
            int out = 0;
            REQUIRE(ring.tryPop(out));
            REQUIRE(out == expected);
            ++expected;
        }
        CHECK(ring.empty());
    }

    // 逐项收发，同样要经过多次回绕。
    for (int i = 0; i < 1000; ++i) {
        REQUIRE(ring.tryPush(i));
        int out = -1;
        REQUIRE(ring.tryPop(out));
        CHECK(out == i);
    }
    CHECK(ring.empty());
}

TEST_CASE("SpscRing works with capacity one") {
    cfx::SpscRing<int> ring(1);
    for (int i = 0; i < 100; ++i) {
        REQUIRE(ring.tryPush(i));
        CHECK(ring.full());
        CHECK_FALSE(ring.tryPush(i + 1));

        int out = -1;
        REQUIRE(ring.tryPop(out));
        CHECK(out == i);
        CHECK(ring.empty());
    }
}

TEST_CASE("SpscRing constructs and destroys non-trivial elements exactly once") {
    Tracked::reset();
    {
        cfx::SpscRing<Tracked> ring(4);
        {
            Tracked first(1);
            Tracked second(3);
            REQUIRE(ring.tryPush(first));
            REQUIRE(ring.tryPush(second));
        }
        // 临时对象已析构，队列里剩两个元素。
        CHECK(Tracked::liveCount == 2);

        {
            Tracked out(0);
            REQUIRE(ring.tryPop(out));
            CHECK(out.value == 1);
        }
        // 队列里剩一个元素。
        CHECK(Tracked::liveCount == 1);
    }
    // 队列析构时必须析构尚未取走的元素。
    CHECK(Tracked::liveCount == 0);
    CHECK(Tracked::constructCount == Tracked::destructCount);
}

TEST_CASE("SpscRing does not construct when full and recovers from a throwing constructor") {
    ThrowOnCopy::liveCount = 0;
    ThrowOnCopy::throwOnCopy = false;
    {
        cfx::SpscRing<ThrowOnCopy> ring(4);
        ThrowOnCopy a(1);
        ThrowOnCopy b(2);
        ThrowOnCopy c(3);

        REQUIRE(ring.tryPush(a));
        REQUIRE(ring.tryPush(b));
        CHECK(ring.size() == 2);

        // 拷贝构造抛异常：异常向外传播，head 不前进，已有元素不受影响。
        ThrowOnCopy::throwOnCopy = true;
        bool threw = false;
        try {
            // GCC 的 warn_unused_result 即使在结果前加 (void) 也会报警，
            // 先接住返回值再忽略。
            const bool pushed = ring.tryPush(c);
            (void)pushed;
        } catch (const std::runtime_error&) {
            threw = true;
        }
        CHECK(threw);
        ThrowOnCopy::throwOnCopy = false;
        CHECK(ring.size() == 2);

        // 之后仍可正常入队，且顺序不变。
        REQUIRE(ring.tryPush(c));

        ThrowOnCopy out(0);
        REQUIRE(ring.tryPop(out));
        CHECK(out.value == 1);
        REQUIRE(ring.tryPop(out));
        CHECK(out.value == 2);
        REQUIRE(ring.tryPop(out));
        CHECK(out.value == 3);
        CHECK(ring.empty());
    }
    CHECK(ThrowOnCopy::liveCount == 0);

    // 满队列时 tryPush 直接返回 false，不构造槽位元素，也不破坏已有元素。
    ThrowOnCopy::liveCount = 0;
    {
        cfx::SpscRing<ThrowOnCopy> ring(1);
        ThrowOnCopy first(7);
        ThrowOnCopy second(8);
        REQUIRE(ring.tryPush(first));
        CHECK_FALSE(ring.tryPush(second));

        ThrowOnCopy out(0);
        REQUIRE(ring.tryPop(out));
        CHECK(out.value == 7);
        CHECK(ring.empty());
    }
    CHECK(ThrowOnCopy::liveCount == 0);
}

TEST_CASE("SpscRing supports move-only element types") {
    cfx::SpscRing<MoveOnly> ring(2);
    REQUIRE(ring.tryPush(MoveOnly(10)));
    REQUIRE(ring.tryPush(MoveOnly(20)));
    CHECK_FALSE(ring.tryPush(MoveOnly(30)));

    MoveOnly out(0);
    REQUIRE(ring.tryPop(out));
    CHECK(out.value == 10);
    REQUIRE(ring.tryPop(out));
    CHECK(out.value == 20);
    CHECK(ring.empty());
}

TEST_CASE("SpscRing cross-thread stress keeps order and produces no loss or duplication") {
    constexpr std::size_t count = 1000000;

    runOrderTest(1024, count);
    runOrderTest(1, 100000);
}

TEST_CASE("SpscRing cross-thread stress with non-trivial elements has no lifetime leaks") {
    constexpr std::size_t count = 50000;
    Tracked::reset();

    cfx::SpscRing<Tracked> ring(64);
    bool orderOk = true;
    bool timedOut = false;
    std::size_t received = 0;

    std::thread consumer([&]() {
        Tracked out(0);
        for (std::size_t i = 0; i < count; ++i) {
            if (!spinUntil([&]() { return ring.tryPop(out); })) {
                timedOut = true;
                return;
            }
            if (out.value != static_cast<int>(i)) {
                orderOk = false;
            }
            ++received;
        }
    });

    std::thread producer([&]() {
        for (std::size_t i = 0; i < count; ++i) {
            const int value = static_cast<int>(i);
            if (!spinUntil([&]() { return ring.tryPush(Tracked(value)); })) {
                timedOut = true;
                return;
            }
        }
    });

    producer.join();
    consumer.join();

    CHECK_FALSE(timedOut);
    CHECK(received == count);
    CHECK(orderOk);
    CHECK(ring.empty());
    // 此时队列为空且消费者线程已退出，所有元素都应已析构。
    CHECK(Tracked::liveCount == 0);
    CHECK(Tracked::constructCount == Tracked::destructCount);
}
