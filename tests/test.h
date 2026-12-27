#pragma once
// Minimal dependency-free test framework: TEST(name) { ... }, CHECK(expression), CHECK_EQ(a, b), SKIP(reason).
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <process.h>
#include <random>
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
// Called by Cases, a random test's loop condition (one call per case): the difftest coverage run (H3_COVERAGE, main.cpp)
// ends a coverage segment there, so a case without a refusal of ours counts as compared even when another case of the
// same test refused (re/tasks/combat.md COV-2). Null otherwise: no effect on a plain run.
inline void (*&CaseBoundaryHook())() {
    static void (*hook)() = nullptr;
    return hook;
}
// H3_CASES_MAX=<n>[:<test>] (diagnostics only, e.g. an order-dependence bisect): at most n cases (in that test only).
inline int CasesCap();
inline int Cases(int n) {
    if (CaseBoundaryHook()) CaseBoundaryHook()();
    int c = (Full() ? n : n / 4) / CaseDivisor();
    const int cap = CasesCap();
    if (cap > 0 && c > cap) c = cap;
    return c > 0 ? c : 1;
}

struct Case {
    const char* name;
    std::function<void()> fn;
};

// A part of a long test (the suite runner splits it across workers): its loop over independent items (maps, saves;
// each item's seed comes from its index) runs only the items with index % count == index. The parts together compare
// exactly what the whole test compares. Set by "--stdin" lines "Name@i/K"; whole by default.
struct PartSpec {
    int index = 0, count = 1;
};
inline PartSpec& Part() {
    static PartSpec p;
    return p;
}
// The item the running test is on (its map, save or case index, set by InPart; 0 until the first InPart) and an epoch
// that changes with every test start and every new item (Stream and Tick restart on it).
struct ItemState {
    uint64_t epoch = 1;
    size_t item = 0;
};
inline ItemState& Item() {
    static ItemState s;
    return s;
}
inline uint64_t NextEpoch() {
    static uint64_t e = 1;
    return ++e;
}
inline bool InPart(size_t item) {
    if (Item().item != item) {
        Item() = {NextEpoch(), item};
        // A new item (a map, a save, a case of an item loop) is a case boundary too (CaseBoundaryHook, COV-2).
        if (CaseBoundaryHook()) CaseBoundaryHook()();
    }
    return Part().count <= 1 || int(item % size_t(Part().count)) == Part().index;
}

// The tests that may be split (TEST_PARTS(name) next to the test: every item loop of it checks InPart, and its final
// checks hold for any part); "--list" marks them with a trailing '+'.
inline std::vector<std::string>& Partable() {
    static std::vector<std::string> names;
    return names;
}
struct PartableRegistrar {
    explicit PartableRegistrar(const char* name) { Partable().push_back(name); }
};
inline bool IsPartable(const char* name) {
    for (const auto& n : Partable())
        if (n == name) return true;
    return false;
}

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
inline int CasesCap() {
    const char* e = std::getenv("H3_CASES_MAX");
    if (!e || !*e) return 0;
    const char* only = std::strchr(e, ':');
    if (only && (!Current().name || std::strcmp(only + 1, Current().name) != 0)) return 0;
    return std::atoi(e);
}

// ---- Case generators that outlive a call (rule B, 2026-12-08) ----
// A function-level static generator in a helper (shared by several tests, or kept across the maps of one test) would
// carry its state from whatever ran before it: a test's cases would depend on the test order (the suite runner's
// workers run tests in another order than one process) and on the split into parts, and a failing case could not be
// rerun alone. Such a generator is a Stream and such a counter a Tick: both restart at every test start and at every
// new item (InPart), from seed = f(their base, the test's name, the item index). Generators local to one TEST body
// (and the per-map streams the loops seed from the map index) are already self-contained and stay as they are.
inline uint32_t Fnv(const char* s) {
    uint32_t h = 2166136261u;
    for (; s && *s; ++s) h = (h ^ uint8_t(*s)) * 16777619u;
    return h;
}
inline uint32_t SeedFor(uint32_t base) {
    uint64_t x = (uint64_t(base) << 32) ^ Fnv(Current().name) ^ (uint64_t(Item().item) * 0x9E3779B97F4A7C15ull);
    x += 0x9E3779B97F4A7C15ull;  // splitmix64's finaliser
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return uint32_t(x ^ (x >> 31));
}
// A std::mt19937 (same interface: operator(), min/max, seed, a std::mt19937& where one is taken) that reseeds itself
// with SeedFor(base) on its first use in each test and item. seed(s) sets a new base.
class Stream {
public:
    using result_type = std::mt19937::result_type;
    explicit Stream(uint32_t base = std::mt19937::default_seed) : base_(base) {}
    static constexpr result_type min() { return std::mt19937::min(); }
    static constexpr result_type max() { return std::mt19937::max(); }
    result_type operator()() { return Engine()(); }
    void seed(uint32_t base) {
        base_ = base;
        epoch_ = 0;
    }
    uint32_t Base() const { return base_; }
    void discard(unsigned long long n) { Engine().discard(n); }
    std::mt19937& Engine() {
        if (epoch_ != Item().epoch) {
            epoch_ = Item().epoch;
            e_.seed(SeedFor(base_));
        }
        return e_;
    }
    operator std::mt19937&() { return Engine(); }

private:
    uint32_t base_;
    uint64_t epoch_ = 0;
    std::mt19937 e_;
};
// A counter that picks every k-th case (++tick % k): restarts in each test and item at a value drawn from
// SeedFor(Fnv(name)) in [0, 840) (840 = lcm(1..8): every phase of a k <= 8 equally likely).
template <class T>
class Tick {
public:
    explicit Tick(const char* name) : salt_(Fnv(name)) {}
    T& operator++() { return ++Value(); }
    T operator++(int) { return Value()++; }
    operator T() { return Value(); }
    T& Value() {
        if (epoch_ != Item().epoch) {
            epoch_ = Item().epoch;
            v_ = T(SeedFor(salt_) % 840u);
        }
        return v_;
    }

private:
    uint32_t salt_;
    uint64_t epoch_ = 0;
    T v_{};
};

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { Registry().push_back({name, std::move(fn)}); }
};

inline void Fail(const char* file, int line, const std::string& what) {
    ++Current().failures;
    std::printf("  FAIL %s:%d: %s\n", file, line, what.c_str());
}

// Checks over the whole test that a part cannot decide alone (a test split by the suite runner, PartSpec): run whole,
// they fail the test as CHECK does; run as a part, they print a "[part-sum]" / "[part-any]" line and the runner
// evaluates the same condition over all parts (the sum of the values, any part reaching the arm).
inline void NeedAtLeast(const char* file, int line, const char* what, long long value, long long min) {
    if (Part().count > 1) std::printf("[part-sum] %s %lld %lld\n", what, value, min);
    else if (value < min) Fail(file, line, std::string(what) + " " + std::to_string(value) + " < " + std::to_string(min));
}
inline void NeedReached(const char* file, int line, const std::string& what, bool reached) {
    if (Part().count > 1) std::printf("[part-any] %d %s\n", reached ? 1 : 0, what.c_str());
    else if (!reached) Fail(file, line, what);
}

// Called after every test with its name (diagnostics; unset: nothing).
inline std::function<void(const char*)>& AfterTest() {
    static std::function<void(const char*)> f;
    return f;
}
// Whether a --stdin worker that has run tests should leave the named one to a fresh process (unset: never): it then
// ends with kRestartCode before the test's RUN line and the suite runner sends the test to a fresh worker (e.g. an
// address space too fragmented for the image's big allocations).
inline constexpr int kRestartCode = 78;
inline std::function<bool(const char*)>& StopWorker() {
    static std::function<bool(const char*)> f;
    return f;
}
// Called before every test with its name (diagnostics; unset: nothing).
inline std::function<void(const char*)>& BeforeTest() {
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

// Whether a test is selected: its name contains one of the filter's '|'-separated substrings (no filter: all) and
// H3_SKIP=<name>|<name>... (whole names) does not leave it out (e.g. the HD stand's own crashes).
inline bool Selected(const char* name, const char* filter) {
    if (filter) {
        const std::string f = filter, n = name;
        bool match = false;
        for (size_t a = 0, b; a <= f.size() && !match; a = b + 1) {
            b = f.find('|', a);
            if (b == std::string::npos) b = f.size();
            match = n.find(f.substr(a, b - a)) != std::string::npos;
        }
        if (!match) return false;
    }
    if (const char* skip = std::getenv("H3_SKIP")) {
        const std::string list = std::string("|") + skip + "|";
        if (list.find(std::string("|") + name + "|") != std::string::npos) return false;
    }
    return true;
}

struct Totals {
    int passed = 0, failed = 0, skipped = 0;
};

// Runs one test and prints its "[ RUN  ]" and result lines ("[  OK  ] name 1.2 s", "[ FAIL ] name (n) 1.2 s",
// "[ SKIP ] name: reason"); the suite runner (tools/scripts/run_suite.py) reads these lines.
inline void RunOne(const Case& c, Totals& t, const char* shown = nullptr) {
    Current() = Context{};
    Current().name = c.name;
    Item() = {NextEpoch(), 0};  // the generators (Stream, Tick) restart with the test
    if (!shown) shown = c.name;
    std::printf("[ RUN  ] %s\n", shown);
    if (const char* fill = std::getenv("H3_STACK_FILL")) FillStack(fill, unsigned(t.passed + t.failed + t.skipped));
    if (BeforeTest()) BeforeTest()(c.name);
    const auto t0 = std::chrono::steady_clock::now();
    c.fn();
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (AfterTest()) AfterTest()(c.name);
    if (Current().skipped) { ++t.skipped; std::printf("[ SKIP ] %s: %s\n", shown, Current().skipReason.c_str()); }
    else if (Current().failures) {
        ++t.failed;
        std::printf("[ FAIL ] %s (%d) %.1f s\n", shown, Current().failures, sec);
    } else {
        ++t.passed;
        std::printf("[  OK  ] %s %.1f s\n", shown, sec);
    }
    std::fflush(stdout);
}

inline int Finish(const Totals& t) {
    std::printf("\n%d passed, %d failed, %d skipped\n", t.passed, t.failed, t.skipped);
    return t.failed;
}

// Calls fn for every test RunAll(filter) would run, in order (H3_FROM, the filter and H3_SKIP applied).
template <class Fn>
void ForSelected(const char* filter, Fn fn) {
    // H3_FROM=<name>: start at that test (a long pass continued after its watchdog's time-out).
    const char* from = std::getenv("H3_FROM");
    bool started = !from || !*from;
    for (auto& c : Registry()) {
        if (!started) {
            if (std::string(c.name) != from) continue;
            started = true;
        }
        if (Selected(c.name, filter)) fn(c);
    }
}

// --list: the names RunAll(filter) would run, one per line, '+' after a partable one (nothing else is printed).
inline void List(const char* filter) {
    ForSelected(filter, [](const Case& c) { std::printf("%s%s\n", c.name, IsPartable(c.name) ? "+" : ""); });
    std::fflush(stdout);
}

// Runs all tests (or those whose name contains filter). Return code: the number of failed tests.
inline int RunAll(const char* filter) {
    Totals t;
    const char* repeat = std::getenv("H3_REPEAT");  // diagnostics: the selected tests n times over
    const int rounds = repeat ? std::atoi(repeat) : 1;
    for (int round = 0; round < rounds; ++round) ForSelected(filter, [&t](const Case& c) { RunOne(c, t); });
    return Finish(t);
}

// --stdin: the tests named on standard input, one exact name per line, each run as soon as its line arrives, until
// the end of the input (the suite runner's work queue: it sends the next name after the previous result line).
// "Name@i/K" runs part i of K of a partable test (its lines show "Name@i/K"). An unknown name prints "[ MISS ] name".
// Return code: the number of failed tests.
inline int RunFromStdin() {
    Totals t;
    char line[1024];
    while (std::fgets(line, sizeof line, stdin)) {
        std::string name = line;
        while (!name.empty() && (name.back() == '\n' || name.back() == '\r' || name.back() == ' ')) name.pop_back();
        if (name.empty()) continue;
        std::string base = name;
        PartSpec part;
        if (const size_t at = name.find('@'); at != std::string::npos) {
            base = name.substr(0, at);
            if (std::sscanf(name.c_str() + at + 1, "%d/%d", &part.index, &part.count) != 2 || part.count < 1 ||
                part.index < 0 || part.index >= part.count || !IsPartable(base.c_str()))
                base.clear();
        }
        const Case* found = nullptr;
        for (const auto& c : Registry())
            if (base == c.name) { found = &c; break; }
        if (!found) { std::printf("[ MISS ] %s\n", name.c_str()); std::fflush(stdout); continue; }
        if (t.passed + t.failed + t.skipped > 0 && StopWorker() && StopWorker()(found->name)) {
            std::fflush(stdout);
            std::fflush(stderr);
            std::_Exit(kRestartCode);
        }
        Part() = part;
        RunOne(*found, t, name.c_str());
        Part() = PartSpec{};
    }
    return Finish(t);
}

}  // namespace test

#define TEST_CAT2(a, b) a##b
#define TEST_CAT(a, b) TEST_CAT2(a, b)
#define TEST(name)                                                                        \
    static void TEST_CAT(test_fn_, name)();                                               \
    static test::Registrar TEST_CAT(test_reg_, name)(#name, &TEST_CAT(test_fn_, name));   \
    static void TEST_CAT(test_fn_, name)()
#define TEST_PARTS(name) static test::PartableRegistrar TEST_CAT(test_parts_, name)(#name)
// what: one word (no spaces); the test needs value >= min (summed over the parts of a split test).
#define NEED_AT_LEAST(what, value, min) test::NeedAtLeast(__FILE__, __LINE__, what, (long long)(value), (long long)(min))
// what: the failure text when no part reached it.
#define NEED_REACHED(what, reached) test::NeedReached(__FILE__, __LINE__, what, (reached))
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
