// Automated tests for FIFO, LRU and the adaptive policy.
// Build and run with:  make test
#include "../header/cache.hpp"
#include "../header/controller.hpp"
#include "../header/workload.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// ------------------------------------------------------------ tiny test harness

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++checks;                                                                \
        if (!(cond)) {                                                           \
            ++failures;                                                          \
            std::cerr << "  FAILED " << __FILE__ << ":" << __LINE__ << "  " #cond << "\n"; \
        }                                                                        \
    } while (0)

template <typename A, typename B>
static void checkEqual(const A& actual, const B& expected, const char* what, int line)
{
    ++checks;
    if (!(actual == expected))
    {
        ++failures;
        std::cerr << "  FAILED line " << line << ": " << what << "\n    actual:   " << actual
                  << "\n    expected: " << expected << "\n";
    }
}
#define CHECK_EQ(actual, expected) checkEqual((actual), (expected), #actual, __LINE__)

// Runs f with std::cout silenced and returns what it printed.
template <typename F>
static std::string captureOutput(F f)
{
    std::ostringstream buffer;
    std::streambuf* old = std::cout.rdbuf(buffer.rdbuf());
    try { f(); } catch (...) { std::cout.rdbuf(old); throw; }
    std::cout.rdbuf(old);
    return buffer.str();
}

static bool throwsRuntimeError(Controller& c, Cache& cache, const std::string& cmd)
{
    try { captureOutput([&] { c.handleCreateCommand(cmd, cache); }); }
    catch (const std::runtime_error&) { return true; }
    return false;
}

// ------------------------------------------------------------------ test setup

// Entries from the next victim to the most protected one, e.g. "B,C,D".
static std::string order(const Cache& cache)
{
    std::string result;
    for (const Node* n = cache.getTailNode()->previous; n != cache.getHeaderNode(); n = n->previous)
    {
        if (!result.empty()) result += ",";
        result += n->key;
    }
    return result;
}

struct Env
{
    Controller ctl;
    Cache cache;

    Env(int capacity, policy p)
    {
        captureOutput([&] { ctl.handleCreateCommand("CREATE " + std::to_string(capacity), cache); });
        setMode(p);
    }
    void setMode(policy p)
    {
        captureOutput([&] { ctl.handleModeCommand("MODE", cache, p); });
    }
    std::string put(const std::string& k, const std::string& v = "1")
    {
        std::string evicted;
        ctl.processPut(cache, k, v, evicted);
        return evicted;
    }
    bool get(const std::string& k, bool loadOnMiss = false)
    {
        return ctl.processGet(cache, k, loadOnMiss);
    }
};

// ----------------------------------------------------- naive reference model
// Deliberately simple and slow: a vector, oldest entry first.
struct NaiveCache
{
    policy p;
    std::size_t capacity;
    std::vector<std::pair<std::string, std::string> > items;

    NaiveCache(policy pol, std::size_t cap) : p(pol), capacity(cap) {}

    int find(const std::string& k) const
    {
        for (std::size_t i = 0; i < items.size(); ++i)
            if (items[i].first == k) return static_cast<int>(i);
        return -1;
    }
    void touch(int i)
    {
        std::pair<std::string, std::string> item = items[i];
        items.erase(items.begin() + i);
        items.push_back(item);
    }
    bool get(const std::string& k)
    {
        int i = find(k);
        if (i < 0) return false;
        if (p == policy::LRU) touch(i);
        return true;
    }
    void put(const std::string& k, const std::string& v)
    {
        int i = find(k);
        if (i >= 0)
        {
            items[i].second = v;
            if (p == policy::LRU) touch(i);
            return;
        }
        if (items.size() >= capacity) items.erase(items.begin());
        items.push_back(std::make_pair(k, v));
    }
    void remove(const std::string& k)
    {
        int i = find(k);
        if (i >= 0) items.erase(items.begin() + i);
    }
    std::string order() const
    {
        std::string result;
        for (std::size_t i = 0; i < items.size(); ++i)
        {
            if (i) result += ",";
            result += items[i].first;
        }
        return result;
    }
};

// Hits of a read-through cache of the given policy over a GET sequence.
static int naiveHits(policy p, std::size_t capacity, const std::vector<std::string>& keys)
{
    NaiveCache c(p, capacity);
    int hits = 0;
    for (std::size_t i = 0; i < keys.size(); ++i)
    {
        if (c.get(keys[i])) ++hits;
        else c.put(keys[i], keys[i]);
    }
    return hits;
}

// Small deterministic generator so the tests never depend on the platform's <random>.
struct Lcg
{
    std::uint64_t s;
    explicit Lcg(std::uint64_t seed) : s(seed) {}
    unsigned next(unsigned bound)
    {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<unsigned>((s >> 33) % bound);
    }
};

// ------------------------------------------------------------------------ tests

static void test_fifo_spec_example()
{
    Env e(3, policy::FIFO);
    e.put("A"); e.put("B"); e.put("C");
    CHECK(e.get("A"));                       // reading A must NOT protect it in FIFO
    CHECK_EQ(e.put("D"), std::string("A"));  // A is the oldest entry -> evicted
    CHECK_EQ(order(e.cache), std::string("B,C,D"));
    CHECK_EQ(e.ctl.getEvictions(), 1);
    CHECK(e.cache.checkInvariants());
}

static void test_lru_spec_example()
{
    Env e(3, policy::LRU);
    e.put("A"); e.put("B"); e.put("C");
    CHECK(e.get("A"));                       // A becomes the most recently used
    CHECK_EQ(e.put("D"), std::string("B"));  // B is the least recently used -> evicted
    CHECK_EQ(order(e.cache), std::string("C,A,D"));
    CHECK(e.cache.checkInvariants());
}

static void test_put_on_existing_key()
{
    {
        Env e(2, policy::FIFO);
        e.put("A", "1"); e.put("B", "1");
        CHECK_EQ(e.put("A", "2"), std::string(""));      // update: no eviction, no duplicate
        CHECK_EQ(e.cache.getCurrentCount(), 2);
        CHECK_EQ(e.put("C"), std::string("A"));          // FIFO: A kept its original position
        CHECK_EQ(order(e.cache), std::string("B,C"));
    }
    {
        Env e(2, policy::LRU);
        e.put("A", "1"); e.put("B", "1");
        e.put("A", "2");                                 // LRU: A becomes the MRU entry
        CHECK_EQ(e.put("C"), std::string("B"));
        CHECK_EQ(order(e.cache), std::string("A,C"));
        std::string v;
        e.ctl.processGet(e.cache, "A", false, &v);
        CHECK_EQ(v, std::string("2"));                   // the new value is what GET returns
    }
}

static void test_failed_get_does_not_reorder()
{
    Env e(3, policy::LRU);
    e.put("A"); e.put("B"); e.put("C");
    CHECK(!e.get("Z"));
    CHECK_EQ(order(e.cache), std::string("A,B,C"));
    CHECK_EQ(e.ctl.getMisses(), 1);
    CHECK_EQ(e.cache.getCurrentCount(), 3);              // an interactive miss inserts nothing
}

static void test_remove()
{
    Env e(3, policy::LRU);
    e.put("A"); e.put("B"); e.put("C");
    std::string out = captureOutput([&] { e.ctl.handleRemoveCommand("REMOVE B", e.cache); });
    CHECK(out.find("REMOVED") != std::string::npos);
    CHECK_EQ(order(e.cache), std::string("A,C"));
    CHECK(!e.get("B"));
    CHECK(e.cache.checkInvariants());

    out = captureOutput([&] { e.ctl.handleRemoveCommand("REMOVE Z", e.cache); });
    CHECK(out.find("NOT PRESENT") != std::string::npos);
    CHECK_EQ(order(e.cache), std::string("A,C"));
    CHECK_EQ(e.ctl.getEvictions(), 0);                    // manual REMOVE is not an eviction
}

static void test_policy_switch_keeps_each_policy_exact()
{
    // LRU -> FIFO: FIFO must evict by insertion order, not by recency.
    Env e(3, policy::LRU);
    e.put("A"); e.put("B"); e.put("C");
    e.get("A");                                           // recency order now B,C,A
    e.setMode(policy::FIFO);
    CHECK_EQ(order(e.cache), std::string("A,B,C"));       // insertion order restored
    CHECK_EQ(e.put("D"), std::string("A"));
    CHECK_EQ(order(e.cache), std::string("B,C,D"));
    CHECK(e.cache.checkInvariants());

    // FIFO -> LRU: the current order is the starting recency order.
    e.setMode(policy::LRU);
    CHECK_EQ(order(e.cache), std::string("B,C,D"));
    e.get("B");
    CHECK_EQ(e.put("E"), std::string("C"));
    CHECK_EQ(order(e.cache), std::string("D,B,E"));
    CHECK(e.cache.checkInvariants());

    bool rejected = false;
    try { e.cache.setPolicy(policy::ADAPTIVE); } catch (const std::invalid_argument&) { rejected = true; }
    CHECK(rejected);
}

static void test_create_validation_and_commands()
{
    Controller c; Cache cache;
    CHECK(throwsRuntimeError(c, cache, "CREATE 0"));
    CHECK(throwsRuntimeError(c, cache, "CREATE -3"));
    CHECK(throwsRuntimeError(c, cache, "CREATE abc"));
    CHECK(throwsRuntimeError(c, cache, "CREATE 3x"));
    CHECK(throwsRuntimeError(c, cache, "CREATE"));
    CHECK(!throwsRuntimeError(c, cache, "create 5"));
    CHECK_EQ(c.getCapacity(), 5);

    // commands before CREATE
    Controller fresh; Cache freshCache;
    bool threw = false;
    try { captureOutput([&] { fresh.handlePutCommand("PUT A 1", freshCache); }); }
    catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);

    // a second CREATE wipes entries and statistics
    captureOutput([&] {
        c.handlePutCommand("PUT A 1", cache);
        c.handleGetCommand("GET A", cache);
        c.handleCreateCommand("CREATE 2", cache);
    });
    CHECK_EQ(cache.getCurrentCount(), 0);
    CHECK_EQ(c.getHits(), 0);
    CHECK_EQ(c.getCapacity(), 2);
}

static void test_output_formats_and_stats()
{
    Controller c; Cache cache;
    std::string out = captureOutput([&] {
        c.handleCreateCommand("CREATE 3", cache);
        c.handleModeCommand("MODE LRU", cache, policy::LRU);
        c.handlePutCommand("PUT A 1", cache);
        c.handlePutCommand("PUT B 2", cache);
        c.handlePutCommand("PUT C 3", cache);
    });
    out = captureOutput([&] { c.handleStatsCommand("STATS", cache); });
    CHECK(out.find("N/A") != std::string::npos);          // no GET yet -> hit rate is N/A

    out = captureOutput([&] { c.handleGetCommand("GET A", cache); });
    CHECK_EQ(out, std::string("HIT: 1\n"));
    out = captureOutput([&] { c.handlePutCommand("PUT D 4", cache); });
    CHECK_EQ(out, std::string("OK  (evicted B)\n"));
    out = captureOutput([&] { c.handleGetCommand("GET Z", cache); });
    CHECK_EQ(out, std::string("MISS: key not found\n"));
    out = captureOutput([&] { c.handleDisplayCommand("DISPLAY", cache); });
    CHECK(out.find("C=3, A=1, D=4") != std::string::npos);
    CHECK(out.find("size 3/3") != std::string::npos);
    out = captureOutput([&] { c.handleStatsCommand("STATS", cache); });
    CHECK(out.find("Hit rate: 50.00%") != std::string::npos);
    CHECK(out.find("Evictions: 1") != std::string::npos);

    out = captureOutput([&] { c.handleClearCommand("CLEAR", cache); });
    CHECK_EQ(cache.getCurrentCount(), 0);
    CHECK(cache.checkInvariants());
}

// Random PUT / GET / REMOVE sequences against the naive model, both policies.
static void test_randomized_against_reference_model()
{
    const policy policies[] = { policy::FIFO, policy::LRU };
    const int capacities[] = { 1, 2, 3, 5, 8 };
    for (int pi = 0; pi < 2; ++pi)
        for (int ci = 0; ci < 5; ++ci)
        {
            const int cap = capacities[ci];
            Env e(cap, policies[pi]);
            NaiveCache ref(policies[pi], static_cast<std::size_t>(cap));
            Lcg rng(1000 + 10 * pi + ci);
            bool allMatched = true;
            for (int step = 0; step < 3000 && allMatched; ++step)
            {
                const std::string key(1, static_cast<char>('A' + rng.next(12)));
                const unsigned op = rng.next(10);
                if (op < 4)
                {
                    const std::string value = std::to_string(step);
                    e.put(key, value);
                    ref.put(key, value);
                }
                else if (op < 8)
                {
                    std::string value;
                    const bool hit = e.ctl.processGet(e.cache, key, false, &value);
                    const bool refHit = ref.get(key);
                    if (hit != refHit) allMatched = false;
                    if (hit && value != ref.items[ref.find(key)].second) allMatched = false;
                }
                else
                {
                    e.cache.DelElement(key);
                    ref.remove(key);
                }
                if (order(e.cache) != ref.order() || !e.cache.checkInvariants())
                    allMatched = false;
            }
            CHECK(allMatched);
        }
}

// Reference model that knows two stamps per entry, so it can follow policy switches exactly:
//   FIFO victim = smallest insertStamp, LRU victim = smallest useStamp.
// Switching FIFO -> LRU restarts recency from insertion order (as documented in Cache::setPolicy).
struct StampModel
{
    struct Item { std::string key, value; long insertStamp, useStamp; };
    std::vector<Item> items;
    policy active;
    std::size_t capacity;
    long clock;

    StampModel(policy p, std::size_t cap) : active(p), capacity(cap), clock(0) {}

    int find(const std::string& k) const
    {
        for (std::size_t i = 0; i < items.size(); ++i) if (items[i].key == k) return static_cast<int>(i);
        return -1;
    }
    void put(const std::string& k, const std::string& v)
    {
        int i = find(k);
        if (i >= 0)
        {
            items[i].value = v;
            if (active == policy::LRU) items[i].useStamp = ++clock;
            return;
        }
        if (items.size() >= capacity)
        {
            std::size_t victim = 0;
            for (std::size_t j = 1; j < items.size(); ++j)
            {
                const long a = (active == policy::FIFO) ? items[j].insertStamp : items[j].useStamp;
                const long b = (active == policy::FIFO) ? items[victim].insertStamp : items[victim].useStamp;
                if (a < b) victim = j;
            }
            items.erase(items.begin() + victim);
        }
        Item item = { k, v, ++clock, 0 };
        item.useStamp = item.insertStamp;
        items.push_back(item);
    }
    bool get(const std::string& k)
    {
        int i = find(k);
        if (i < 0) return false;
        if (active == policy::LRU) items[i].useStamp = ++clock;
        return true;
    }
    void remove(const std::string& k)
    {
        int i = find(k);
        if (i >= 0) items.erase(items.begin() + i);
    }
    void setMode(policy p)
    {
        if (p == active) return;
        if (p == policy::LRU)
            for (std::size_t i = 0; i < items.size(); ++i) items[i].useStamp = items[i].insertStamp;
        active = p;
    }
    // next victim first, most protected last
    std::string order() const
    {
        std::vector<Item> sorted = items;
        const bool fifo = (active == policy::FIFO);
        std::sort(sorted.begin(), sorted.end(), [fifo](const Item& a, const Item& b) {
            return fifo ? a.insertStamp < b.insertStamp : a.useStamp < b.useStamp;
        });
        std::string result;
        for (std::size_t i = 0; i < sorted.size(); ++i) { if (i) result += ","; result += sorted[i].key; }
        return result;
    }
};

// Random PUT / GET / REMOVE with random FIFO <-> LRU switches in between:
// the cache must match the stamp model exactly after every single step.
static void test_randomized_with_policy_switching()
{
    for (unsigned seed = 1; seed <= 5; ++seed)
    {
        const int cap = 2 + static_cast<int>(seed);       // 3..7
        Env e(cap, policy::FIFO);
        StampModel model(policy::FIFO, static_cast<std::size_t>(cap));
        Lcg rng(seed * 4242);
        bool ok = true;
        for (int step = 0; step < 4000 && ok; ++step)
        {
            const std::string key(1, static_cast<char>('A' + rng.next(10)));
            const unsigned op = rng.next(12);
            if (op < 2)
            {
                const policy next = (model.active == policy::FIFO) ? policy::LRU : policy::FIFO;
                e.setMode(next);
                model.setMode(next);
            }
            else if (op < 6)
            {
                e.put(key, std::to_string(step));
                model.put(key, std::to_string(step));
            }
            else if (op < 10)
            {
                if (e.get(key) != model.get(key)) ok = false;
            }
            else
            {
                e.cache.DelElement(key);
                model.remove(key);
            }
            if (e.cache.getPolicy() != model.active) ok = false;
            if (order(e.cache) != model.order()) ok = false;
            if (!e.cache.checkInvariants()) ok = false;
        }
        CHECK(ok);
    }
}

static void test_adaptive_schedule()
{
    Env e(3, policy::FIFO);
    e.ctl.setAdaptiveParameters(8, 4);
    e.setMode(policy::ADAPTIVE);
    const char* keys = "ABCDEFGHIJKLMNOP";
    for (int i = 0; i < 7; ++i) e.get(std::string(1, keys[i]), true);
    CHECK_EQ(e.ctl.getEvaluationCount(), 0);              // not before W = 8 GETs
    e.get("H", true);
    CHECK_EQ(e.ctl.getEvaluationCount(), 1);              // first evaluation after W GETs
    for (int i = 0; i < 3; ++i) e.get("I", true);
    CHECK_EQ(e.ctl.getEvaluationCount(), 1);
    e.get("J", true);
    CHECK_EQ(e.ctl.getEvaluationCount(), 2);              // then every E = 4 GETs
    for (int i = 0; i < 4; ++i) e.get("K", true);
    CHECK_EQ(e.ctl.getEvaluationCount(), 3);
    CHECK_EQ(e.ctl.getWindowElementCount(), 8);           // the window never grows past W
}

static void test_put_and_remove_are_not_recorded_in_window()
{
    Env e(3, policy::FIFO);
    e.ctl.setAdaptiveParameters(8, 4);
    e.put("A"); e.put("B");
    e.cache.DelElement("A");
    CHECK_EQ(e.ctl.getWindowElementCount(), 0);
    e.get("B");
    CHECK_EQ(e.ctl.getWindowElementCount(), 1);
}

static void test_adaptive_switches_when_lru_is_better()
{
    // cap 2, window  A X1 A X2 A X3 A X4:  LRU hits 3 times, FIFO only 2.
    Env e(2, policy::FIFO);
    e.ctl.setAdaptiveParameters(8, 4);
    e.setMode(policy::ADAPTIVE);
    const char* seq[] = { "A", "X1", "A", "X2", "A", "X3", "A", "X4" };
    for (int i = 0; i < 8; ++i) e.get(seq[i], true);
    CHECK_EQ(e.ctl.getEvaluationCount(), 1);
    CHECK(e.cache.getPolicy() == policy::LRU);
    CHECK_EQ(e.ctl.getPolicySwitchCount(), 1);
    CHECK(e.cache.checkInvariants());
    std::string stats = captureOutput([&] { e.ctl.handleStatsCommand("STATS", e.cache); });
    CHECK(stats.find("ADAPTIVE (active policy: LRU)") != std::string::npos);
    CHECK(stats.find("FIFO 2 hits, LRU 3 hits") != std::string::npos);
}

static void test_adaptive_keeps_policy_on_tie_and_isolates_shadow_stats()
{
    // Cyclic scan over 4 keys with capacity 3: both policies get 0 hits -> tie.
    Env e(3, policy::FIFO);
    e.ctl.setAdaptiveParameters(8, 4);
    e.setMode(policy::ADAPTIVE);
    const char* keys = "ABCD";
    const int total = 40;
    for (int i = 0; i < total; ++i) e.get(std::string(1, keys[i % 4]), true);

    CHECK_EQ(e.ctl.getPolicySwitchCount(), 0);
    CHECK(e.cache.getPolicy() == policy::FIFO);
    CHECK(e.ctl.getEvaluationCount() > 0);
    // Main statistics are exactly those of one FIFO cache: shadows leaked nothing.
    CHECK_EQ(e.ctl.getHits(), 0);
    CHECK_EQ(e.ctl.getMisses(), total);
    CHECK_EQ(e.ctl.getEvictions(), total - 3);
}

// At every evaluation the controller must choose exactly what the naive model says.
static void test_adaptive_decision_matches_reference()
{
    const int W = 16, E = 8, cap = 3;
    for (unsigned seed = 1; seed <= 6; ++seed)
    {
        Env e(cap, policy::FIFO);
        e.ctl.setAdaptiveParameters(W, E);
        e.setMode(policy::ADAPTIVE);
        Lcg rng(seed * 12345);
        std::vector<std::string> history;
        policy expected = policy::FIFO;
        int expectedSwitches = 0;
        bool ok = true;
        for (int n = 1; n <= 600 && ok; ++n)
        {
            // phases with different hot sets so that both policies win at some point
            const unsigned phase = static_cast<unsigned>((n / 100) % 3);
            const unsigned width = (phase == 0) ? 3 : (phase == 1 ? 6 : 4);
            const std::string key(1, static_cast<char>('A' + rng.next(width)));
            history.push_back(key);
            e.get(key, true);

            if (n >= W && (n - W) % E == 0)
            {
                std::vector<std::string> window(history.end() - W, history.end());
                const int f = naiveHits(policy::FIFO, cap, window);
                const int l = naiveHits(policy::LRU, cap, window);
                if (l > f && expected != policy::LRU) { expected = policy::LRU; ++expectedSwitches; }
                else if (f > l && expected != policy::FIFO) { expected = policy::FIFO; ++expectedSwitches; }
                if (e.cache.getPolicy() != expected) ok = false;
                if (e.ctl.getPolicySwitchCount() != expectedSwitches) ok = false;
            }
            if (!e.cache.checkInvariants()) ok = false;
        }
        CHECK(ok);
        CHECK(expectedSwitches > 0);   // sanity: the scenario really exercises switching
    }
}

static void test_fixed_modes_never_switch()
{
    const policy fixed[] = { policy::FIFO, policy::LRU };
    for (int i = 0; i < 2; ++i)
    {
        Env e(2, fixed[i]);
        e.ctl.setAdaptiveParameters(8, 4);
        const char* seq[] = { "A", "X1", "A", "X2", "A", "X3", "A", "X4" };
        for (int r = 0; r < 5; ++r)
            for (int k = 0; k < 8; ++k) e.get(seq[k], true);
        CHECK_EQ(e.ctl.getPolicySwitchCount(), 0);
        CHECK(e.cache.getPolicy() == fixed[i]);
        CHECK_EQ(e.ctl.getEvaluationCount(), 0);          // evaluations only run in ADAPTIVE mode
    }
}

static void test_adaptive_parameter_validation()
{
    Controller c;
    bool a = false, b = false;
    try { c.setAdaptiveParameters(0, 5); } catch (const std::runtime_error&) { a = true; }
    try { c.setAdaptiveParameters(5, -1); } catch (const std::runtime_error&) { b = true; }
    CHECK(a);
    CHECK(b);
}

// Smoke test with the team's workload generators: counters must add up.
static void test_workload_smoke()
{
    const Workload workloads[] = {
        WorkloadGenerator::repeatedHotSet(5, 600, 7),
        WorkloadGenerator::sequentialScan(200),
        WorkloadGenerator::changingHotSet(4, 600, 100, 7)
    };
    const policy modes[] = { policy::FIFO, policy::LRU, policy::ADAPTIVE };
    for (int w = 0; w < 3; ++w)
        for (int m = 0; m < 3; ++m)
        {
            Env e(4, policy::FIFO);
            e.ctl.setAdaptiveParameters(100, 25);
            e.setMode(modes[m]);
            for (std::size_t i = 0; i < workloads[w].size(); ++i)
                e.get(workloads[w][i].key, true);
            CHECK_EQ(static_cast<std::size_t>(e.ctl.getHits() + e.ctl.getMisses()), workloads[w].size());
            CHECK(e.cache.getCurrentCount() <= 4);
            CHECK(e.cache.checkInvariants());
        }
}

int main()
{
    struct { const char* name; void (*fn)(); } tests[] = {
        { "FIFO spec example", test_fifo_spec_example },
        { "LRU spec example", test_lru_spec_example },
        { "PUT on existing key", test_put_on_existing_key },
        { "failed GET does not reorder", test_failed_get_does_not_reorder },
        { "REMOVE", test_remove },
        { "policy switch keeps each policy exact", test_policy_switch_keeps_each_policy_exact },
        { "CREATE validation / commands", test_create_validation_and_commands },
        { "output formats and STATS", test_output_formats_and_stats },
        { "randomized vs reference model", test_randomized_against_reference_model },
        { "randomized with policy switching", test_randomized_with_policy_switching },
        { "adaptive schedule (W, E)", test_adaptive_schedule },
        { "PUT/REMOVE not in window", test_put_and_remove_are_not_recorded_in_window },
        { "adaptive switches to LRU", test_adaptive_switches_when_lru_is_better },
        { "adaptive tie + shadow stat isolation", test_adaptive_keeps_policy_on_tie_and_isolates_shadow_stats },
        { "adaptive decision vs reference", test_adaptive_decision_matches_reference },
        { "fixed modes never switch", test_fixed_modes_never_switch },
        { "adaptive parameter validation", test_adaptive_parameter_validation },
        { "workload smoke test", test_workload_smoke },
    };

    for (std::size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i)
    {
        const int before = failures;
        try { tests[i].fn(); }
        catch (const std::exception& ex)
        {
            ++failures;
            std::cerr << "  EXCEPTION in test: " << ex.what() << "\n";
        }
        std::cout << (failures == before ? "[ OK ] " : "[FAIL] ") << tests[i].name << "\n";
    }
    std::cout << "\n" << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
