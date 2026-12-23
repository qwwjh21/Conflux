// SpscRing 独立压测程序（不进 doctest 测试集，ctest 标签 stress）。
//
// 用法：cfx_spsc_ring_stress [iterations=2000000] [capacity=1024]
// 容量必须是 2 的幂。生产者线程按序写入 Payload（sequence 与按位取反的
// 校验字段），消费者线程逐项校验顺序与完整性，最后输出耗时与吞吐。

#include <cfx/core/SpscRing.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace {

struct Payload {
    std::uint64_t sequence;
    std::uint64_t inverted;

    Payload() : sequence(0), inverted(0) {}
    Payload(std::uint64_t seq, std::uint64_t inv)
        : sequence(seq)
        , inverted(inv)
    {
    }
};

bool isPowerOfTwo(std::size_t value) {
    return value != 0 && (value & (value - 1)) == 0;
}

}  // 匿名命名空间

int main(int argc, char** argv) {
    std::size_t iterations = 2000000;
    std::size_t capacity = 1024;

    if (argc > 1) {
        iterations = static_cast<std::size_t>(std::strtoull(argv[1], nullptr, 10));
    }
    if (argc > 2) {
        capacity = static_cast<std::size_t>(std::strtoull(argv[2], nullptr, 10));
    }
    if (iterations == 0 || !isPowerOfTwo(capacity)) {
        std::fprintf(stderr,
                     "用法: %s [iterations>0] [capacity=power of two]\n",
                     argv[0]);
        return 2;
    }

    cfx::SpscRing<Payload> ring(capacity);
    std::atomic<bool> orderBroken{false};
    std::atomic<bool> timedOut{false};
    std::size_t received = 0;

    const auto start = std::chrono::steady_clock::now();

    std::thread consumer([&]() {
        for (std::size_t i = 0; i < iterations; ++i) {
            Payload item;
            while (!ring.tryPop(item)) {
                // 正常压测不会走到超时分支；这里只防止实现出错时卡死。
                if (std::chrono::steady_clock::now() - start >
                    std::chrono::seconds(60)) {
                    timedOut = true;
                    return;
                }
            }
            if (item.sequence != i || item.inverted != ~item.sequence) {
                orderBroken = true;
            }
            ++received;
        }
    });

    std::thread producer([&]() {
        for (std::size_t i = 0; i < iterations; ++i) {
            const Payload item(i, ~static_cast<std::uint64_t>(i));
            while (!ring.tryPush(item)) {
                if (std::chrono::steady_clock::now() - start >
                    std::chrono::seconds(60)) {
                    timedOut = true;
                    return;
                }
            }
        }
    });

    producer.join();
    consumer.join();

    const auto elapsed = std::chrono::steady_clock::now() - start;
    const double elapsedMs =
        std::chrono::duration<double, std::milli>(elapsed).count();
    const double throughputMops =
        elapsedMs > 0.0 ? static_cast<double>(iterations) / elapsedMs / 1000.0 : 0.0;

    const bool ok = !timedOut && !orderBroken && received == iterations && ring.empty();

    std::printf("SpscRing stress: iterations=%zu capacity=%zu\n",
                iterations, capacity);
    std::printf("elapsed=%.2f ms throughput=%.2f Mops/s received=%zu\n",
                elapsedMs, throughputMops, received);
    std::printf("result: %s\n", ok ? "PASS" : "FAIL");

    return ok ? 0 : 1;
}
