// Unit tests for src/prime_sieve.hpp: segmented_sieve + fast_uint64_to_str.
// Self-contained, no third-party framework. Verification strategy:
//   - Trial-division reference implementation (obviously correct, slow)
//   - Known mathematical values (pi(N) prime-counting function)
//   - Block-splitting cross-checks against a full-range sieve
// All checks are real computations; nothing is mocked.

#include "../src/prime_sieve.hpp"

#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++g_failures;                                               \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)

#define CHECK_EQ(a, b)                                                  \
    do {                                                                \
        ++g_checks;                                                     \
        auto va_ = (a);                                                 \
        auto vb_ = (b);                                                 \
        if (!(va_ == vb_)) {                                            \
            ++g_failures;                                               \
            std::printf("FAIL %s:%d: %s == %s (%llu vs %llu)\n",        \
                        __FILE__, __LINE__, #a, #b,                     \
                        static_cast<unsigned long long>(va_),           \
                        static_cast<unsigned long long>(vb_));          \
        }                                                               \
    } while (0)

// Reference implementation: trial division. O(n * sqrt(n)), use for small ranges only.
static std::vector<uint64_t> reference_primes(uint64_t start, uint64_t end) {
    std::vector<uint64_t> primes;
    if (start < 2) start = 2;
    for (uint64_t n = start; n < end; ++n) {
        bool is_prime = true;
        for (uint64_t d = 2; d * d <= n; ++d) {
            if (n % d == 0) { is_prime = false; break; }
        }
        if (is_prime) primes.push_back(n);
    }
    return primes;
}

static void check_ranges_equal(const std::vector<uint64_t>& got,
                               const std::vector<uint64_t>& expected,
                               const char* label) {
    ++g_checks;
    if (got != expected) {
        ++g_failures;
        std::printf("FAIL %s: size %zu vs %zu", label, got.size(), expected.size());
        for (size_t i = 0; i < got.size() && i < expected.size() && i < 5; ++i) {
            std::printf(" [%zu]=%llu/%llu", i,
                        static_cast<unsigned long long>(got[i]),
                        static_cast<unsigned long long>(expected[i]));
        }
        std::printf("\n");
    }
}

// ---------------------------------------------------------------------------
// segmented_sieve: boundary conditions
// ---------------------------------------------------------------------------
static void test_boundaries() {
    // end <= 2 → empty
    CHECK(prime::segmented_sieve(0, 0).empty());
    CHECK(prime::segmented_sieve(0, 2).empty());
    CHECK(prime::segmented_sieve(2, 2).empty());
    CHECK(prime::segmented_sieve(5, 2).empty());

    // start clamped up to 2
    check_ranges_equal(prime::segmented_sieve(0, 10), {2, 3, 5, 7}, "[0,10)");
    check_ranges_equal(prime::segmented_sieve(1, 10), {2, 3, 5, 7}, "[1,10)");
    check_ranges_equal(prime::segmented_sieve(2, 10), {2, 3, 5, 7}, "[2,10)");

    // odd_bits == 0 early-return path; start == 2 still emits the prime 2
    check_ranges_equal(prime::segmented_sieve(2, 3), {2}, "[2,3)");

    // empty / degenerate windows
    CHECK(prime::segmented_sieve(4, 4).empty());
    CHECK(prime::segmented_sieve(4, 5).empty());   // no odd number < 5 from 5
    CHECK(prime::segmented_sieve(9, 9).empty());
    CHECK(prime::segmented_sieve(100, 100).empty());
}

// ---------------------------------------------------------------------------
// segmented_sieve vs trial-division reference on assorted windows
// ---------------------------------------------------------------------------
static void test_against_reference() {
    struct Range { uint64_t start, end; const char* label; };
    // Windows chosen to cross 64-bit word boundaries of the bit-packed sieve,
    // to switch the cached small-primes limit, and to hit twin/composite edges.
    const Range ranges[] = {
        {2, 100,          "[2,100)"},
        {3, 999,          "[3,999)"},
        {100, 200,        "[100,200)"},
        {997, 1005,       "[997,1005)"} ,        // around the largest prime < 1000
        {1021, 1023,      "[1021,1023)"},        // even window around a prime
        {4095, 4099,      "[4095,4099)"},        // power-of-two neighborhood
        {65535, 65540,    "[65535,65540)"},      // 2^16 boundary
        {99961, 100000,   "[99961,100000)"},
        {12345, 23456,    "[12345,23456)"},      // limit cache rebuild (sqrt grows)
        {65536, 66560,    "[65536,66560)"},      // first odd > 2^16
        {104729, 104731,  "[104729,104731)"},    // single candidate (the 10000th prime)
        {999983, 1000002, "[999983,1000002)"},   // largest prime < 10^6
    };
    for (const auto& r : ranges) {
        check_ranges_equal(prime::segmented_sieve(r.start, r.end),
                           reference_primes(r.start, r.end), r.label);
    }
}

// ---------------------------------------------------------------------------
// Known mathematical values: pi(N), first primes
// ---------------------------------------------------------------------------
static void test_known_values() {
    // First 25 primes
    const std::vector<uint64_t> first25 = {
        2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43,
        47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97};
    check_ranges_equal(prime::segmented_sieve(2, 100), first25, "primes<100");

    // pi(10^6) = 78498, pi(10^7) = 664579 (verified mathematical constants)
    CHECK_EQ(prime::segmented_sieve(2, 1000000ull).size(), 78498ull);
    CHECK_EQ(prime::segmented_sieve(2, 10000000ull).size(), 664579ull);

    // Largest prime below 10^6
    CHECK_EQ(prime::segmented_sieve(999980, 1000000ull).back(), 999983ull);
}

// ---------------------------------------------------------------------------
// Block-splitting: sum of blocks must equal the full-range result
// ---------------------------------------------------------------------------
static void test_block_splitting() {
    constexpr uint64_t kLimit = 1000000;
    constexpr uint64_t kBlock = 7777;   // intentionally not 64-bit aligned
    const auto full = prime::segmented_sieve(2, kLimit);
    CHECK_EQ(full.size(), 78498ull);

    std::vector<uint64_t> merged;
    merged.reserve(full.size());
    for (uint64_t start = 2; start < kLimit; start += kBlock) {
        uint64_t end = start + kBlock;
        if (end > kLimit) end = kLimit;
        auto part = prime::segmented_sieve(start, end);
        merged.insert(merged.end(), part.begin(), part.end());
    }
    check_ranges_equal(merged, full, "block-split [2,10^6) with block=7777");
}

// ---------------------------------------------------------------------------
// fast_uint64_to_str
// ---------------------------------------------------------------------------
static void test_fast_uint64_to_str() {
    auto to_str = [](uint64_t v) {
        char buf[24];
        char* end = util::fast_uint64_to_str(v, buf);
        return std::string(buf, end);
    };

    CHECK(to_str(0) == "0");
    for (uint64_t v = 1; v < 10; ++v) {
        CHECK(to_str(v) == std::to_string(v));
    }
    CHECK(to_str(10) == "10");
    CHECK(to_str(99) == "99");
    CHECK(to_str(100) == "100");
    CHECK(to_str(123456789) == "123456789");
    CHECK(to_str(UINT64_MAX) == "18446744073709551615");

    // Deterministic LCG sweep (fixed seed, reproducible) vs std::to_string
    uint64_t x = 88172645463325252ull;
    for (int i = 0; i < 1000; ++i) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        CHECK(to_str(x) == std::to_string(x));
    }
}

// ---------------------------------------------------------------------------
// Concurrent calls: thread_local sieve caches rebuilt in parallel
// ---------------------------------------------------------------------------
static void test_multithreaded() {
    constexpr int kThreads = 8;
    std::vector<std::thread> threads;
    std::vector<std::vector<uint64_t>> results(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([t, &results]() {
            // Interleaved ranges force repeated cache rebuilds on each thread.
            uint64_t start = 2 + static_cast<uint64_t>(t) * 5000;
            results[t] = prime::segmented_sieve(start, start + 12345);
        });
    }
    for (auto& th : threads) th.join();

    for (int t = 0; t < kThreads; ++t) {
        uint64_t start = 2 + static_cast<uint64_t>(t) * 5000;
        check_ranges_equal(results[t], reference_primes(start, start + 12345),
                           "multithreaded subrange");
    }
}

int main() {
    test_boundaries();
    test_against_reference();
    test_known_values();
    test_block_splitting();
    test_fast_uint64_to_str();
    test_multithreaded();

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
