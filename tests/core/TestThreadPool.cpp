#include <doctest/doctest.h>

#include <cfx/core/JoiningThread.hpp>
#include <cfx/core/ScopeGuard.hpp>
#include <cfx/core/ThreadPool.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <vector>

namespace {

template <class Pred>
bool waitUntil(Pred&& pred,
               std::chrono::milliseconds timeout = std::chrono::seconds(5)) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!pred()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

int addNumbers(int a, int b) {
    return a + b;
}

}  // 匿名命名空间

TEST_CASE("ThreadPool validates its thread count and reports it") {
    CHECK_THROWS_AS(cfx::ThreadPool(0), std::invalid_argument);

    cfx::ThreadPool pool(3);
    CHECK(pool.threadCount() == 3);

    cfx::ThreadPool defaultPool;
    CHECK(defaultPool.threadCount() >= 1);
}

TEST_CASE("submit runs a callable and returns its result") {
    cfx::ThreadPool pool(2);
    auto future = pool.submit([](int a, int b) { return a + b; }, 20, 22);
    REQUIRE(future.valid());
    CHECK(future.get() == 42);
}

TEST_CASE("submit accepts plain function pointers") {
    cfx::ThreadPool pool(1);
    auto future = pool.submit(&addNumbers, 20, 22);
    CHECK(future.get() == 42);
}

TEST_CASE("submit supports move-only callables, arguments and results") {
    cfx::ThreadPool pool(1);

    auto input = std::make_unique<int>(41);
    auto future = pool.submit(
        [value = std::move(input)](std::unique_ptr<int> extra) {
            return std::make_unique<int>(*value + *extra);
        },
        std::make_unique<int>(1));

    CHECK(input == nullptr);
    auto result = future.get();
    REQUIRE(result != nullptr);
    CHECK(*result == 42);
}

TEST_CASE("submit decays arguments; std::ref shares caller state") {
    cfx::ThreadPool pool(1);
    int value = 0;
    auto future = pool.submit([](int& slot) { slot = 42; }, std::ref(value));
    future.get();
    CHECK(value == 42);
}

TEST_CASE("task exceptions are rethrown from future and the worker survives") {
    cfx::ThreadPool pool(1);

    auto failing = pool.submit([]() -> int {
        throw std::runtime_error("task failed");
    });
    CHECK_THROWS_AS(failing.get(), std::runtime_error);

    auto next = pool.submit([] { return 7; });
    CHECK(next.get() == 7);
}

TEST_CASE("tasks execute on worker threads rather than the caller") {
    cfx::ThreadPool pool(1);
    auto future = pool.submit([] { return std::this_thread::get_id(); });
    CHECK(future.get() != std::this_thread::get_id());
}

TEST_CASE("ThreadPool runs tasks concurrently across its workers") {
    cfx::ThreadPool pool(3);
    std::atomic<int> arrived{0};
    std::atomic<bool> release{false};
    // 后声明：任何失败路径都先放行阻塞任务，再析构线程池，避免测试挂死。
    auto releaser = cfx::makeScopeGuard([&] {
        release.store(true, std::memory_order_release);
    });

    std::vector<std::future<void>> futures;
    for (int i = 0; i < 3; ++i) {
        futures.push_back(pool.submit([&] {
            arrived.fetch_add(1, std::memory_order_acq_rel);
            while (!release.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
        }));
    }

    const bool allArrived = waitUntil([&] {
        return arrived.load(std::memory_order_acquire) == 3;
    });
    release.store(true, std::memory_order_release);
    for (auto& future : futures) {
        future.get();
    }
    CHECK(allArrived);
}

TEST_CASE("many concurrent tasks each run exactly once with the right result") {
    constexpr int taskCount = 4000;
    constexpr long long expected =
        static_cast<long long>(taskCount - 1) * taskCount / 2;

    cfx::ThreadPool pool(4);
    std::atomic<long long> sum{0};
    std::vector<std::future<int>> futures;
    futures.reserve(taskCount);

    for (int i = 0; i < taskCount; ++i) {
        futures.push_back(pool.submit([i, &sum] {
            sum.fetch_add(i, std::memory_order_relaxed);
            return i;
        }));
    }

    long long futureSum = 0;
    for (auto& future : futures) {
        futureSum += future.get();
    }
    CHECK(futureSum == expected);
    CHECK(sum.load(std::memory_order_relaxed) == expected);
}

TEST_CASE("a worker task can submit nested work and wait for it") {
    cfx::ThreadPool pool(2);
    auto outer = pool.submit([&pool] {
        auto inner = pool.submit([] { return 21; });
        return inner.get() * 2;
    });
    CHECK(outer.get() == 42);
}

TEST_CASE("destructor drains queued tasks before workers exit") {
    std::atomic<int> completed{0};
    std::atomic<bool> started{false};
    std::atomic<bool> release{false};
    std::vector<std::future<int>> futures;

    {
        cfx::ThreadPool pool(1);
        // 后声明：正常或异常退出时都先放行阻塞任务，再析构线程池。
        auto releaser = cfx::makeScopeGuard([&] {
            release.store(true, std::memory_order_release);
        });

        futures.push_back(pool.submit([&] {
            started.store(true, std::memory_order_release);
            while (!release.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            return -1;
        }));
        REQUIRE(waitUntil([&] {
            return started.load(std::memory_order_acquire);
        }));

        for (int i = 0; i < 16; ++i) {
            futures.push_back(pool.submit([&completed, i] {
                completed.fetch_add(1, std::memory_order_relaxed);
                return i;
            }));
        }
    }

    CHECK(completed.load(std::memory_order_relaxed) == 16);
    CHECK(futures.front().get() == -1);
    for (std::size_t i = 0; i < 16; ++i) {
        CHECK(futures[i + 1].get() == static_cast<int>(i));
    }
}

TEST_CASE("destructor blocks until the running task finishes") {
    std::atomic<bool> started{false};
    std::atomic<bool> finished{false};
    std::atomic<bool> release{false};
    std::atomic<bool> destroying{false};
    std::atomic<bool> destroyed{false};
    std::future<void> future;

    auto pool = std::make_unique<cfx::ThreadPool>(1);
    future = pool->submit([&] {
        started.store(true, std::memory_order_release);
        while (!release.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        finished.store(true, std::memory_order_release);
    });
    REQUIRE(waitUntil([&] {
        return started.load(std::memory_order_acquire);
    }));

    cfx::JoiningThread destroyer([&] {
        destroying.store(true, std::memory_order_release);
        pool.reset();
        destroyed.store(true, std::memory_order_release);
    });

    const bool destroyingSeen = waitUntil([&] {
        return destroying.load(std::memory_order_acquire);
    });
    if (destroyingSeen) {
        // 任务仍被阻塞在 release 上；析构若正确阻塞，此时不应完成。
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const bool destroyedWhileTaskBlocked =
        destroyed.load(std::memory_order_acquire);

    release.store(true, std::memory_order_release);
    destroyer.join();

    CHECK(destroyingSeen);
    CHECK_FALSE(destroyedWhileTaskBlocked);
    CHECK(destroyed.load(std::memory_order_acquire));
    CHECK(finished.load(std::memory_order_acquire));
    future.get();
}

TEST_CASE("ThreadPool is non-copyable") {
    static_assert(!std::is_copy_constructible_v<cfx::ThreadPool>);
    static_assert(!std::is_copy_assignable_v<cfx::ThreadPool>);
}
