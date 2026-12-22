#include <doctest/doctest.h>

#include <cfx/core/JoiningThread.hpp>

#include <atomic>
#include <chrono>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <utility>

namespace {

bool waitUntil(const std::atomic<bool>& flag,
               std::chrono::milliseconds timeout = std::chrono::seconds(5)) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!flag.load(std::memory_order_acquire)) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

}  // 匿名命名空间

TEST_CASE("JoiningThread is default-constructible and empty") {
    cfx::JoiningThread thread;
    CHECK_FALSE(thread.joinable());
    CHECK(thread.getId() == std::thread::id{});
    thread.requestStop();
    thread.join();
    CHECK_FALSE(thread.joinable());
}

TEST_CASE("JoiningThread runs a callable with arguments") {
    std::atomic<int> result{0};
    cfx::JoiningThread thread{
        [&result](int a, int b) {
            result.store(a + b, std::memory_order_release);
        },
        20,
        22,
    };

    REQUIRE(thread.joinable());
    CHECK(thread.getId() != std::thread::id{});

    thread.join();
    CHECK_FALSE(thread.joinable());
    CHECK(result.load(std::memory_order_acquire) == 42);

    thread.join();  // 幂等，再次调用安全
    CHECK_FALSE(thread.joinable());
}

TEST_CASE("destruction requests stop and joins a cooperative worker") {
    std::atomic<bool> started{false};
    std::atomic<bool> observedStop{false};
    std::atomic<bool> exited{false};

    {
        cfx::JoiningThread thread{[&](std::stop_token token) {
            started.store(true, std::memory_order_release);
            while (!token.stop_requested()) {
                std::this_thread::yield();
            }
            observedStop.store(true, std::memory_order_release);
            exited.store(true, std::memory_order_release);
        }};

        REQUIRE(waitUntil(started));
        CHECK_FALSE(thread.getStopToken().stop_requested());
        CHECK(thread.getStopToken().stop_possible());
    }

    CHECK(observedStop.load(std::memory_order_acquire));
    CHECK(exited.load(std::memory_order_acquire));
}

TEST_CASE("requestStop is cooperative and idempotent") {
    std::atomic<bool> started{false};
    std::atomic<bool> exited{false};

    cfx::JoiningThread thread{[&](std::stop_token token) {
        started.store(true, std::memory_order_release);
        while (!token.stop_requested()) {
            std::this_thread::yield();
        }
        exited.store(true, std::memory_order_release);
    }};

    REQUIRE(waitUntil(started));
    thread.requestStop();
    thread.requestStop();
    CHECK(thread.getStopToken().stop_requested());

    thread.join();
    CHECK(exited.load(std::memory_order_acquire));
    CHECK_FALSE(thread.joinable());
}

TEST_CASE("join waits for natural completion without requesting stop") {
    std::atomic<bool> release{false};
    std::atomic<bool> sawStop{true};
    std::atomic<bool> finished{false};

    cfx::JoiningThread thread{[&](std::stop_token token) {
        while (!release.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        sawStop.store(token.stop_requested(), std::memory_order_release);
        finished.store(true, std::memory_order_release);
    }};

    std::thread releaser{[&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        release.store(true, std::memory_order_release);
    }};
    thread.join();
    releaser.join();

    CHECK(finished.load(std::memory_order_acquire));
    CHECK_FALSE(sawStop.load(std::memory_order_acquire));
    CHECK_FALSE(thread.joinable());
}

TEST_CASE("JoiningThread is move-only and moving leaves the source safe") {
    static_assert(!std::is_copy_constructible_v<cfx::JoiningThread>);
    static_assert(!std::is_copy_assignable_v<cfx::JoiningThread>);
    static_assert(std::is_nothrow_move_constructible_v<cfx::JoiningThread>);
    static_assert(std::is_nothrow_move_assignable_v<cfx::JoiningThread>);

    std::atomic<bool> started{false};
    std::atomic<bool> release{false};
    std::atomic<bool> finishedWithoutStop{false};

    {
        cfx::JoiningThread first{[&](std::stop_token token) {
            started.store(true, std::memory_order_release);
            while (!release.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            finishedWithoutStop.store(!token.stop_requested(),
                                      std::memory_order_release);
        }};
        REQUIRE(waitUntil(started));

        cfx::JoiningThread second(std::move(first));
        CHECK_FALSE(first.joinable());
        CHECK(first.getId() == std::thread::id{});
        CHECK(second.joinable());

        // 在 moved-from 包装对象上的操作不得影响已移出的线程。
        first.requestStop();
        first.join();

        release.store(true, std::memory_order_release);
        second.join();
        CHECK(finishedWithoutStop.load(std::memory_order_acquire));
        CHECK_FALSE(second.joinable());
    }
}

TEST_CASE("move assignment stops and joins the old worker before replacing it") {
    std::atomic<bool> oldStarted{false};
    std::atomic<bool> oldExited{false};
    std::atomic<bool> newFinished{false};

    cfx::JoiningThread target{[&](std::stop_token token) {
        oldStarted.store(true, std::memory_order_release);
        while (!token.stop_requested()) {
            std::this_thread::yield();
        }
        oldExited.store(true, std::memory_order_release);
    }};
    REQUIRE(waitUntil(oldStarted));

    cfx::JoiningThread source{[&] {
        newFinished.store(true, std::memory_order_release);
    }};

    target = std::move(source);

    CHECK(oldExited.load(std::memory_order_acquire));
    CHECK_FALSE(source.joinable());

    target.join();
    CHECK(newFinished.load(std::memory_order_acquire));
    CHECK_FALSE(target.joinable());
}

TEST_CASE("JoiningThread injects stop_token before trailing arguments") {
    int result = 0;
    std::atomic<bool> exited{false};
    {
        cfx::JoiningThread thread{
            [&](std::stop_token token, int* out) {
                while (!token.stop_requested()) {
                    std::this_thread::yield();
                }
                *out = 7;
                exited.store(true, std::memory_order_release);
            },
            &result,
        };
        thread.requestStop();
    }
    CHECK(result == 7);
    CHECK(exited.load(std::memory_order_acquire));
}
