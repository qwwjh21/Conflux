#include <doctest/doctest.h>

#include <cfx/core/scopeGuard.hpp>

#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace {

struct NoexceptCallable {
    NoexceptCallable() = default;
    NoexceptCallable(const NoexceptCallable&) = delete;
    NoexceptCallable& operator=(const NoexceptCallable&) = delete;
    NoexceptCallable(NoexceptCallable&&) noexcept = default;
    NoexceptCallable& operator=(NoexceptCallable&&) noexcept = default;

    void operator()() noexcept {}
};

}  // 匿名命名空间

TEST_CASE("ScopeGuard runs the callable once at scope exit") {
    int calls = 0;
    {
        cfx::ScopeGuard guard{[&calls] { ++calls; }};
        CHECK(calls == 0);
        CHECK(guard.isActive());
    }
    CHECK(calls == 1);
}

TEST_CASE("ScopeGuard guards run in reverse construction order") {
    std::string order;
    {
        cfx::ScopeGuard first{[&order] { order += 'a'; }};
        cfx::ScopeGuard second{[&order] { order += 'b'; }};
    }
    CHECK(order == "ba");
}

TEST_CASE("dismiss disarms the guard permanently") {
    int calls = 0;
    {
        auto guard = cfx::makeScopeGuard([&calls] { ++calls; });
        guard.dismiss();
        guard.dismiss();
        CHECK_FALSE(guard.isActive());
        guard.invoke();
        CHECK(calls == 0);
    }
    CHECK(calls == 0);
}

TEST_CASE("invoke runs now and disarms the guard") {
    int calls = 0;
    {
        auto guard = cfx::makeScopeGuard([&calls] { ++calls; });
        guard.invoke();
        CHECK(calls == 1);
        CHECK_FALSE(guard.isActive());
        guard.invoke();
        CHECK(calls == 1);
    }
    CHECK(calls == 1);
}

TEST_CASE("a throwing invoke still leaves the guard disarmed") {
    int calls = 0;
    {
        auto guard = cfx::makeScopeGuard([&calls] {
            ++calls;
            throw std::runtime_error("boom");
        });
        CHECK_THROWS_AS(guard.invoke(), std::runtime_error);
        CHECK(calls == 1);
        CHECK_FALSE(guard.isActive());
        guard.invoke();
        CHECK(calls == 1);
    }
    CHECK(calls == 1);
}

TEST_CASE("ScopeGuard runs while the stack unwinds") {
    int calls = 0;
    try {
        auto guard = cfx::makeScopeGuard([&calls] { ++calls; });
        throw std::runtime_error("boom");
    } catch (const std::runtime_error&) {
    }
    CHECK(calls == 1);
}

TEST_CASE("moving a ScopeGuard disarms the source") {
    int calls = 0;
    {
        auto original = cfx::makeScopeGuard([&calls] { ++calls; });
        auto moved = std::move(original);

        CHECK_FALSE(original.isActive());
        CHECK(moved.isActive());

        original.dismiss();
        original.invoke();
        CHECK(calls == 0);
    }
    CHECK(calls == 1);
}

TEST_CASE("ScopeGuard stores move-only callables") {
    int calls = 0;
    {
        auto owner = std::make_unique<int>(41);
        auto guard = cfx::makeScopeGuard(
            [owner = std::move(owner), &calls]() mutable {
                ++calls;
                ++*owner;
            });
        CHECK(guard.isActive());
        CHECK(owner == nullptr);
    }
    CHECK(calls == 1);
}

TEST_CASE("ScopeGuard type traits match the move-only contract") {
    using Guard = cfx::ScopeGuard<NoexceptCallable>;

    static_assert(!std::is_copy_constructible_v<Guard>);
    static_assert(!std::is_copy_assignable_v<Guard>);
    static_assert(std::is_move_constructible_v<Guard>);
    static_assert(!std::is_move_assignable_v<Guard>);
    static_assert(std::is_nothrow_move_constructible_v<Guard>);
    static_assert(std::is_nothrow_destructible_v<Guard>);
    static_assert(noexcept(std::declval<Guard&>().dismiss()));
    static_assert(noexcept(std::declval<Guard&>().invoke()));
}
