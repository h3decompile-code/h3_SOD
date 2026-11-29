#pragma once
// Minimal dependency-free test framework: TEST(name) { ... }, CHECK(expression), CHECK_EQ(a, b), SKIP(reason).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <process.h>
#include <string>
#include <vector>

namespace test {

// Installed game folder: the H3_ORIGINAL_DIR env variable, otherwise the path set at build time. Empty: no data.
inline std::string OriginalDir() {
    if (const char* e = std::getenv("H3_ORIGINAL_DIR")) if (*e) return e;
#ifdef H3_ORIGINAL_DIR
    return H3_ORIGINAL_DIR;
#else
    return std::string();
#endif
}

// A name in %TEMP% for this process's temporary file or folder: "<base>_<pid>". Several suite runs (other worktrees)
// share %TEMP%; a fixed name let one run delete or rewrite another's files (Diff_Gzip read a half-written map,
// Diff_Traits_Synthetic's tables vanished under the image's loader).
inline std::string TempName(const char* base) { return std::string(base) + "_" + std::to_string(_getpid()); }

// The full run: H3_FULL set (and not "0"). Without it the tests over the test maps and saves take a sample.
inline bool Full() {
    const char* e = std::getenv("H3_FULL");
    return e && *e && std::string(e) != "0";
}
// Every n-th element (the first, n+1-th, ...) unless the run is full.
template <class T>
std::vector<T> Sample(std::vector<T> v, size_t n = 8) {
    if (Full() || n <= 1) return v;
    std::vector<T> out;
    for (size_t i = 0; i < v.size(); i += n) out.push_back(v[i]);
    return out;
}

// A random test's case count: n in the full run, a quarter (at least 1) otherwise.
// CaseDivisor: a rerun of a random test under another generator setting (Diff_Combat_Biased) takes a part of it.
inline int& CaseDivisor() {
    static int d = 1;
    return d;
}
inline int Cases(int n) {
    const int c = (Full() ? n : n / 4) / CaseDivisor();
    return c > 0 ? c : 1;
}

struct Case {
    const char* name;
    std::function<void()> fn;
};

inline std::vector<Case>& Registry() {
    static std::vector<Case> cases;
    return cases;
}

struct Context {
    int failures = 0;
    bool skipped = false;
    std::string skipReason;
    const char* name = nullptr;  // the running test (for the abort handlers)
};

inline Context& Current() {
    static Context ctx;
    return ctx;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { Registry().push_back({name, std::move(fn)}); }
};

inline void Fail(const char* file, int line, const std::string& what) {
    ++Current().failures;
    std::printf("  FAIL %s:%d: %s\n", file, line, what.c_str());
}

// Called after every test with its name (diagnostics; unset: nothing).
inline std::function<void(const char*)>& AfterTest() {
    static std::function<void(const char*)> f;
    return f;
}

// H3_STACK_FILL (diagnostics): before every test the 256 KB of stack below the runner's frame are filled - a number:
// that byte; "r<seed>": a pseudo-random dword pattern of that seed, another for each test run. Image code reads
// uninitialized stack (what earlier tests left there): a crash that depends on the tests run before may show up in a
// short run this way.
__declspec(noinline) inline void FillStack(const char* mode, unsigned seed) {
    volatile unsigned buf[64 * 1024];
    const bool random = mode[0] == 'r';
    const unsigned b = unsigned(std::atoi(mode)) & 0xff;
    unsigned x = (seed + (random ? unsigned(std::atoi(mode + 1)) * 7919u : 0)) * 2654435761u + 1;
    for (unsigned i = 0; i < 64 * 1024; ++i) {
        x = x * 1664525u + 1013904223u;
        buf[i] = random ? x : b * 0x01010101u;
    }
}

// Runs all tests (or those whose name contains filter). Return code: the number of failed tests.
inline int RunAll(const char* filter) {
    int failed = 0, passed = 0, skipped = 0;
    const char* repeat = std::getenv("H3_REPEAT");  // diagnostics: the selected tests n times over
    const int rounds = repeat ? std::atoi(repeat) : 1;
    // H3_FROM=<name>: start at that test (a long pass continued after its watchdog's time-out).
    const char* from = std::getenv("H3_FROM");
    bool started = !from || !*from;
    for (int round = 0; round < rounds; ++round)
    for (auto& c : Registry()) {
        if (!started) {
            if (std::string(c.name) != from) continue;
            started = true;
        }
        if (filter) {  // substrings separated by '|': any of them
            const std::string f = filter, name = c.name;
            bool match = false;
            for (size_t a = 0, b; a <= f.size() && !match; a = b + 1) {
                b = f.find('|', a);
                if (b == std::string::npos) b = f.size();
                match = name.find(f.substr(a, b - a)) != std::string::npos;
            }
            if (!match) continue;
        }
        // H3_SKIP=<name>|<name>...: these tests (whole names) are left out (e.g. the HD stand's own crashes).
        if (const char* skip = std::getenv("H3_SKIP")) {
            const std::string list = std::string("|") + skip + "|";
            if (list.find(std::string("|") + c.name + "|") != std::string::npos) continue;
        }
        Current() = Context{};
        Current().name = c.name;
        std::printf("[ RUN  ] %s\n", c.name);
        if (const char* fill = std::getenv("H3_STACK_FILL")) FillStack(fill, unsigned(passed + failed + skipped));
        const auto t0 = std::chrono::steady_clock::now();
        c.fn();
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (AfterTest()) AfterTest()(c.name);
        if (Current().skipped) { ++skipped; std::printf("[ SKIP ] %s: %s\n", c.name, Current().skipReason.c_str()); }
        else if (Current().failures) {
            ++failed;
            std::printf("[ FAIL ] %s (%d) %.1f s\n", c.name, Current().failures, sec);
        } else {
            ++passed;
            std::printf("[  OK  ] %s %.1f s\n", c.name, sec);
        }
    }
    std::printf("\n%d passed, %d failed, %d skipped\n", passed, failed, skipped);
    return failed;
}

}  // namespace test

#define TEST_CAT2(a, b) a##b
#define TEST_CAT(a, b) TEST_CAT2(a, b)
#define TEST(name)                                                                        \
    static void TEST_CAT(test_fn_, name)();                                               \
    static test::Registrar TEST_CAT(test_reg_, name)(#name, &TEST_CAT(test_fn_, name));   \
    static void TEST_CAT(test_fn_, name)()
#define CHECK(expr) \
    do { if (!(expr)) test::Fail(__FILE__, __LINE__, #expr); } while (0)
#define CHECK_EQ(a, b)                                                                                     \
    do {                                                                                                   \
        auto test_a_ = (a); auto test_b_ = (b);                                                            \
        if (!(test_a_ == test_b_))                                                                         \
            test::Fail(__FILE__, __LINE__, std::string(#a " == " #b " (") + std::to_string(test_a_) + " vs " + \
                                               std::to_string(test_b_) + ")");                             \
    } while (0)
#define SKIP(reason) \
    do { test::Current().skipped = true; test::Current().skipReason = (reason); return; } while (0)
