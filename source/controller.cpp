#include "../header/controller.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace
{
    bool isBlank(char c)
    {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    }

    // Everything after the command word, without surrounding blanks.
    std::string argumentsOf(const std::string& line)
    {
        std::size_t i = 0;
        while (i < line.size() && isBlank(line[i])) ++i;     // leading blanks
        while (i < line.size() && !isBlank(line[i])) ++i;    // the command word
        while (i < line.size() && isBlank(line[i])) ++i;     // blanks before the arguments
        std::size_t end = line.size();
        while (end > i && isBlank(line[end - 1])) --end;
        return line.substr(i, end - i);
    }

    // "key rest of the line" -> key, rest
    void splitFirstWord(const std::string& text, std::string& first, std::string& rest)
    {
        std::size_t i = 0;
        while (i < text.size() && !isBlank(text[i])) ++i;
        first = text.substr(0, i);
        while (i < text.size() && isBlank(text[i])) ++i;
        rest = text.substr(i);
    }

    bool isSingleWord(const std::string& text)
    {
        if (text.empty())
            return false;
        for (std::size_t i = 0; i < text.size(); ++i)
            if (isBlank(text[i]))
                return false;
        return true;
    }

    bool parsePositiveInt(const std::string& text, int& result)
    {
        if (!isSingleWord(text))
            return false;
        errno = 0;
        char* end = nullptr;
        const long value = std::strtol(text.c_str(), &end, 10);
        if (errno == ERANGE || *end != '\0' || value <= 0 || value > INT_MAX)
            return false;
        result = static_cast<int>(value);
        return true;
    }

    const int kMaxWorkloadNumber = 5000000;   // sanity limit for keys / requests typed by the user

    int boundedWorkloadDefault(long long value)
    {
        return static_cast<int>(std::max(1LL, std::min(value, static_cast<long long>(kMaxWorkloadNumber))));
    }

    std::vector<std::string> splitWords(const std::string& text)
    {
        std::vector<std::string> words;
        std::size_t i = 0;
        while (i < text.size())
        {
            while (i < text.size() && isBlank(text[i])) ++i;
            std::size_t start = i;
            while (i < text.size() && !isBlank(text[i])) ++i;
            if (i > start)
                words.push_back(text.substr(start, i - start));
        }
        return words;
    }

    std::string lowerCase(std::string text)
    {
        for (std::size_t i = 0; i < text.size(); ++i)
            text[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
        return text;
    }

    bool parseCount(const std::string& text, int& result)
    {
        return parsePositiveInt(text, result) && result <= kMaxWorkloadNumber;
    }

    bool parseSeedValue(const std::string& text, std::uint64_t& result)
    {
        if (text.empty() || text[0] == '-' || text[0] == '+')
            return false;
        errno = 0;
        char* end = nullptr;
        const unsigned long long value = std::strtoull(text.c_str(), &end, 10);
        if (errno == ERANGE || *end != '\0')
            return false;
        result = static_cast<std::uint64_t>(value);
        return true;
    }

    std::string hitRateText(const RunSummary& r)
    {
        if (r.hits + r.misses == 0)
            return "N/A";
        std::ostringstream out;
        out << std::fixed << std::setprecision(2) << 100.0 * r.hits / (r.hits + r.misses) << "%";
        return out.str();
    }

    const char* policyName(policy p)
    {
        switch (p)
        {
            case policy::FIFO: return "FIFO";
            case policy::LRU: return "LRU";
            default: return "ADAPTIVE";
        }
    }
}

Controller::Controller()
{
    shadowLRU.setPolicy(policy::LRU);   // shadowFIFO keeps the default FIFO
}

Controller::~Controller()
{
    clearWindow();
}

// ------------------------------------------------------------------ helpers

void Controller::requireCreated() const
{
    if (cacheCapacity <= 0)
        throw std::runtime_error("cache has not been created: use CREATE <capacity> first");
}

void Controller::resetStatistics()
{
    cacheHit = 0;
    cacheMiss = 0;
    removeCount = 0;
    policyChangeCount = 0;
    evaluationCount = 0;
    lastFifoHits = 0;
    lastLruHits = 0;
    lastEvaluatedRequests = 0;
    clearWindow();
    requestsLeftTillTest = rollingWindowSize;
}

void Controller::changeCacheCapacity(int newCapacity, Cache& cacheObj)
{
    if (newCapacity <= 0)
        throw std::runtime_error("capacity must be a positive integer");
    while (cacheObj.getCurrentCount() > newCapacity)
    {
        cacheObj.evictVictim();
        ++removeCount;
    }
    cacheCapacity = newCapacity;
}

void Controller::setAdaptiveParameters(int windowSize, int evaluationInterval)
{
    if (windowSize <= 0 || evaluationInterval <= 0)
        throw std::runtime_error("window size and evaluation interval must be positive");
    rollingWindowSize = windowSize;
    testingFreq = evaluationInterval;
    clearWindow();
    requestsLeftTillTest = rollingWindowSize;
}

// Evicts first if the cache is full, then inserts. The eviction is counted here
// (main cache only; shadow caches evict on their own and are never counted).
bool Controller::insertNewKey(Cache& cacheObj, const std::string& key, const std::string& value,
                              std::string& evictedKey)
{
    bool evicted = false;
    if (cacheObj.getCurrentCount() >= cacheCapacity)
    {
        evictedKey = cacheObj.evictVictim();
        ++removeCount;
        evicted = true;
    }
    cacheObj.addNewElement(key, value);
    return evicted;
}

// ------------------------------------------------------------- request window

void Controller::pushWindowKey(const std::string& key)
{
    Node* node = new Node();
    node->key = key;
    node->previous = WindowTailNode;
    if (WindowTailNode != nullptr)
        WindowTailNode->next = node;
    else
        WindowHeaderNode = node;
    WindowTailNode = node;
    ++windowElementCount;

    while (windowElementCount > rollingWindowSize)   // rolling: the oldest request drops out
        popWindowFront();
}

void Controller::popWindowFront()
{
    Node* oldest = WindowHeaderNode;
    WindowHeaderNode = oldest->next;
    if (WindowHeaderNode != nullptr)
        WindowHeaderNode->previous = nullptr;
    else
        WindowTailNode = nullptr;
    delete oldest;
    --windowElementCount;
}

void Controller::clearWindow()
{
    while (WindowHeaderNode != nullptr)
        popWindowFront();
}

// ------------------------------------------------------------ adaptive policy

// A shadow cache sees the same GET keys as the main cache. A miss loads the
// key (read-through) because the window holds only keys, not values, and
// without loading an empty shadow could never produce a hit.
bool Controller::simulateShadowGet(Cache& shadow, const std::string& key)
{
    std::string ignored;
    if (shadow.getKeysValue(key, ignored))      // LRU shadow also moves the key to MRU
        return true;

    if (shadow.getCurrentCount() >= cacheCapacity)
        shadow.evictVictim();                   // shadow evictions are not counted anywhere
    shadow.addNewElement(key, key);
    return false;
}

void Controller::testChangingPolicy(Cache& cacheObj)
{
    requireCreated();

    // Both shadows start empty, with the same capacity as the main cache,
    // and receive exactly the same requests in exactly the same order.
    shadowFIFO.clear();
    shadowLRU.clear();

    int fifoHits = 0;
    int lruHits = 0;
    for (const Node* request = WindowHeaderNode; request != nullptr; request = request->next)
    {
        if (simulateShadowGet(shadowFIFO, request->key))
            ++fifoHits;
        if (simulateShadowGet(shadowLRU, request->key))
            ++lruHits;
    }

    ++evaluationCount;
    lastFifoHits = fifoHits;
    lastLruHits = lruHits;
    lastEvaluatedRequests = windowElementCount;

    // Same number of requests on both sides, so comparing hits equals comparing hit rates.
    // Only a strictly better policy wins; on a tie the current policy stays.
    policy chosen = cacheObj.getPolicy();
    if (lruHits > fifoHits)
        chosen = policy::LRU;
    else if (fifoHits > lruHits)
        chosen = policy::FIFO;

    if (chosen != cacheObj.getPolicy())
    {
        cacheObj.setPolicy(chosen);
        ++policyChangeCount;
    }
}

// Called after every GET. The window and the countdown always run; the
// evaluation only has an effect while the mode is ADAPTIVE.
void Controller::recordGetForAdaptation(Cache& cacheObj, const std::string& key)
{
    pushWindowKey(key);

    if (requestsLeftTillTest > 0)
        --requestsLeftTillTest;
    if (requestsLeftTillTest == 0)
    {
        requestsLeftTillTest = testingFreq;
        if (adaptiveMode)
            testChangingPolicy(cacheObj);
    }
}

// ------------------------------------------------------- non-printing core

bool Controller::processPut(Cache& cacheObj, const std::string& key, const std::string& value,
                            std::string& evictedKey)
{
    requireCreated();

    if (cacheObj.doesKeyExit(key))
    {
        cacheObj.changeKeysValue(key, value);   // no duplicate key, no eviction
        return false;
    }
    return insertNewKey(cacheObj, key, value, evictedKey);
}

bool Controller::processGet(Cache& cacheObj, const std::string& key, bool loadOnMiss,
                            std::string* valueOut)
{
    requireCreated();

    std::string value;
    const bool hit = cacheObj.getKeysValue(key, value);
    if (hit)
    {
        ++cacheHit;
        if (valueOut != nullptr)
            *valueOut = value;
    }
    else
    {
        ++cacheMiss;
        if (loadOnMiss)
        {
            std::string evictedKey;
            insertNewKey(cacheObj, key, key, evictedKey);
        }
    }

    recordGetForAdaptation(cacheObj, key);
    return hit;
}

// ------------------------------------------------------------------ commands

void Controller::handleCreateCommand(const std::string& inputCommand, Cache& cacheObj)
{
    int capacity = 0;
    if (!parsePositiveInt(argumentsOf(inputCommand), capacity))
        throw std::runtime_error("invalid capacity: usage CREATE <positive integer>");

    cacheObj.clear();           // the active policy / mode is kept
    changeCacheCapacity(capacity, cacheObj);
    resetStatistics();          // a new cache starts from zero
    std::cout << "OK: cache created with capacity " << capacity << "\n";
}

void Controller::handlePutCommand(const std::string& inputCommand, Cache& cacheObj)
{
    std::string key, value;
    splitFirstWord(argumentsOf(inputCommand), key, value);
    if (key.empty() || value.empty())
        throw std::runtime_error("usage: PUT <key> <value>");

    requireCreated();
    const bool existed = cacheObj.doesKeyExit(key);
    std::string evictedKey;
    const bool evicted = processPut(cacheObj, key, value, evictedKey);

    if (existed)
        std::cout << "OK  (updated)\n";
    else if (evicted)
        std::cout << "OK  (evicted " << evictedKey << ")\n";
    else
        std::cout << "OK\n";
}

void Controller::handleGetCommand(const std::string& inputCommand, Cache& cacheObj)
{
    const std::string key = argumentsOf(inputCommand);
    if (!isSingleWord(key))
        throw std::runtime_error("usage: GET <key>");

    std::string value;
    if (processGet(cacheObj, key, false, &value))
        std::cout << "HIT: " << value << "\n";
    else
        std::cout << "MISS: key not found\n";
}

void Controller::handleRemoveCommand(const std::string& inputCommand, Cache& cacheObj)
{
    const std::string key = argumentsOf(inputCommand);
    if (!isSingleWord(key))
        throw std::runtime_error("usage: REMOVE <key>");

    requireCreated();
    if (cacheObj.DelElement(key))
        std::cout << "REMOVED\n";
    else
        std::cout << "NOT PRESENT (no change)\n";
}

void Controller::handleDisplayCommand(const std::string& inputCommand, Cache& cacheObj)
{
    (void)inputCommand;
    requireCreated();

    const policy active = cacheObj.getPolicy();
    std::cout << "[" << (adaptiveMode ? "ADAPTIVE: active " : "") << policyName(active) << "] "
              << (active == policy::FIFO ? "oldest -> newest"
                                         : "least recently used -> most recently used")
              << "\n  ";

    // The list is stored newest/MRU first, so walk it from the tail sentinel.
    if (cacheObj.getCurrentCount() == 0)
        std::cout << "(empty)";
    bool first = true;
    for (const Node* n = cacheObj.getTailNode()->previous; n != cacheObj.getHeaderNode(); n = n->previous)
    {
        if (!first)
            std::cout << ", ";
        std::cout << n->key << "=" << n->value;
        first = false;
    }
    std::cout << "\n  size " << cacheObj.getCurrentCount() << "/" << cacheCapacity << "\n";
}

void Controller::handleStatsCommand(const std::string& inputCommand, Cache& cacheObj)
{
    (void)inputCommand;

    std::cout << "Mode: ";
    if (adaptiveMode)
        std::cout << "ADAPTIVE (active policy: " << policyName(cacheObj.getPolicy()) << ")\n";
    else
        std::cout << policyName(cacheObj.getPolicy()) << "\n";

    std::cout << "Capacity: ";
    if (cacheCapacity > 0)
        std::cout << cacheCapacity;
    else
        std::cout << "(not created)";
    std::cout << "  Size: " << cacheObj.getCurrentCount() << "\n";

    std::cout << "Hits: " << cacheHit << "  Misses: " << cacheMiss << "  Hit rate: ";
    if (cacheHit + cacheMiss == 0)
        std::cout << "N/A";
    else
        std::cout << std::fixed << std::setprecision(2)
                  << 100.0 * cacheHit / (cacheHit + cacheMiss) << "%";
    std::cout << "\n";

    std::cout << "Evictions: " << removeCount << "\n";

    if (adaptiveMode)
        std::cout << "Policy switches: " << policyChangeCount
                  << "  Evaluations: " << evaluationCount << "\n";
    else
        std::cout << "Policy switches: N/A (not in ADAPTIVE mode)\n";

    if (evaluationCount > 0)
        std::cout << "Last evaluation (" << lastEvaluatedRequests << " GETs): FIFO "
                  << lastFifoHits << " hits, LRU " << lastLruHits << " hits\n";
}

void Controller::handleModeCommand(const std::string& inputCommand, Cache& cacheObj, policy chosenPolicy)
{
    (void)inputCommand;

    applyMode(cacheObj, chosenPolicy);
    if (chosenPolicy == policy::ADAPTIVE)
        std::cout << "Mode: ADAPTIVE (active policy: " << policyName(cacheObj.getPolicy()) << ")\n";
    else
        std::cout << "Mode: " << policyName(chosenPolicy) << "\n";
}

// Silent part of MODE (also used by COMPARE on its fresh caches).
void Controller::applyMode(Cache& cacheObj, policy chosenPolicy)
{
    if (chosenPolicy == policy::ADAPTIVE)
        adaptiveMode = true;            // keeps whichever policy is active now (FIFO on a fresh cache)
    else
    {
        adaptiveMode = false;
        cacheObj.setPolicy(chosenPolicy);
    }
}

void Controller::handleClearCommand(const std::string& inputCommand, Cache& cacheObj)
{
    (void)inputCommand;
    const int removed = cacheObj.getCurrentCount();
    cacheObj.clear();           // entries and order structures; statistics and the request window stay
    std::cout << "OK (cleared " << removed << " entries)\n";
}

// ------------------------------------------------------------------ workloads

RunSummary Controller::runWorkload(Cache& cacheObj, const Workload& workload)
{
    requireCreated();

    const int hits0 = cacheHit, misses0 = cacheMiss, evictions0 = removeCount;
    const int switches0 = policyChangeCount, evaluations0 = evaluationCount;

    RunSummary run;
    for (std::size_t i = 0; i < workload.size(); ++i)
    {
        const WorkloadRequest& request = workload[i];
        ++run.requests;
        if (request.type == RequestType::GET)
        {
            ++run.gets;
            processGet(cacheObj, request.key, true);         // read-through, like the shadow caches
        }
        else if (request.type == RequestType::PUT)
        {
            ++run.puts;
            std::string evictedKey;
            processPut(cacheObj, request.key, request.value, evictedKey);
        }
        else
        {
            ++run.removes;
            cacheObj.DelElement(request.key);                // manual remove: not counted as an eviction
        }
    }

    run.hits = cacheHit - hits0;
    run.misses = cacheMiss - misses0;
    run.evictions = removeCount - evictions0;
    run.policySwitches = policyChangeCount - switches0;
    run.evaluations = evaluationCount - evaluations0;
    return run;
}

RunSummary Controller::runOnFreshCache(policy mode, const Workload& workload) const
{
    requireCreated();

    Controller fresh;
    Cache cache;                                    // empty, FIFO (so ADAPTIVE also starts as FIFO)
    fresh.changeCacheCapacity(cacheCapacity, cache);
    fresh.setAdaptiveParameters(rollingWindowSize, testingFreq);
    fresh.applyMode(cache, mode);
    return fresh.runWorkload(cache, workload);
}

// Built-in names (case-insensitive), each with optional positive numbers; anything else is a file path.
//   hot [hotKeys] [requests]              default: 1.5 x capacity keys, 2000 requests
//   scan [keys]                           default: 2000 distinct keys
//   hotscan [hotKeys] [scanKeys] [hotReq] default: capacity/2 keys, 4 x capacity scan keys, 200 requests per hot phase
//   changing [hotKeys] [requests] [phase] default: capacity keys per phase, 2000 requests, phase of 500
//   last                                  the sequence produced by the last SEED command
Workload Controller::buildWorkload(const std::string& args, std::string& label) const
{
    requireCreated();

    const std::vector<std::string> words = splitWords(args);
    if (words.empty())
        throw std::runtime_error("missing workload: hot | scan | hotscan | changing | last | <file>");

    const std::string name = lowerCase(words[0]);
    const int capacity = cacheCapacity;
    std::ostringstream text;

    // reads words[index] as a positive number, or returns the default when it was not typed
    int values[3] = { 0, 0, 0 };
    const std::size_t given = words.size() - 1;
    auto readNumbers = [&](std::size_t maxCount, const int defaults[3])
    {
        if (given > maxCount)
            throw std::runtime_error("too many arguments for workload '" + name + "'");
        for (std::size_t i = 0; i < 3; ++i)
        {
            values[i] = defaults[i];
            if (i < given && !parseCount(words[i + 1], values[i]))
                throw std::runtime_error("invalid number '" + words[i + 1] + "' (use a positive integer)");
        }
    };

    if (name == "hot")
    {
        const int defaults[3] = { boundedWorkloadDefault(std::max(1LL + capacity, capacity + capacity / 2LL)), 2000, 0 };
        readNumbers(2, defaults);
        text << "hot (" << values[0] << " keys, " << values[1] << " requests, seed " << currentSeed << ")";
        label = text.str();
        return WorkloadGenerator::repeatedHotSet(values[0], values[1], currentSeed);
    }
    if (name == "scan")
    {
        const int defaults[3] = { 2000, 0, 0 };
        readNumbers(1, defaults);
        text << "scan (" << values[0] << " distinct keys)";
        label = text.str();
        return WorkloadGenerator::sequentialScan(values[0]);
    }
    if (name == "hotscan")
    {
        const int defaults[3] = { boundedWorkloadDefault(capacity / 2), boundedWorkloadDefault(4LL * capacity), 200 };
        readNumbers(3, defaults);
        text << "hotscan (hot " << values[0] << " keys x " << values[2] << " requests, scan " << values[1]
             << " keys, hot again; seed " << currentSeed << ")";
        label = text.str();
        return WorkloadGenerator::hotScanHot(values[0], values[2], values[1], currentSeed);
    }
    if (name == "changing")
    {
        const int defaults[3] = { boundedWorkloadDefault(capacity), 2000, 500 };
        readNumbers(3, defaults);
        text << "changing (" << values[0] << " keys per hot set, " << values[1] << " requests, phase "
             << values[2] << ", seed " << currentSeed << ")";
        label = text.str();
        return WorkloadGenerator::changingHotSet(values[0], values[1], values[2], currentSeed);
    }
    if (name == "last")
    {
        if (words.size() != 1)
            throw std::runtime_error("LAST takes no arguments");
        if (lastGeneratedWorkload.empty())
            throw std::runtime_error("no generated sequence yet: use SEED <value> first");
        text << "last SEED sequence (" << lastGeneratedWorkload.size() << " requests)";
        label = text.str();
        return lastGeneratedWorkload;
    }

    Workload fromFile = WorkloadGenerator::fromFile(args);   // the whole argument is the path
    if (fromFile.empty())
        throw std::runtime_error("workload file contains no requests: " + args);
    text << "file " << args << " (" << fromFile.size() << " requests)";
    label = text.str();
    return fromFile;
}

void Controller::handleReplayCommand(const std::string& inputCommand, Cache& cacheObj)
{
    std::string label;
    const Workload workload = buildWorkload(argumentsOf(inputCommand), label);
    const RunSummary run = runWorkload(cacheObj, workload);

    std::cout << "REPLAY " << label << "\n";
    std::cout << "Requests: " << run.requests << " (GET " << run.gets << ", PUT " << run.puts
              << ", REMOVE " << run.removes << ")\n";
    std::cout << "Hits: " << run.hits << "  Misses: " << run.misses
              << "  Hit rate: " << hitRateText(run) << "  Evictions: " << run.evictions << "\n";
    if (adaptiveMode)
        std::cout << "Policy switches: " << run.policySwitches << "  Evaluations: " << run.evaluations
                  << "  (active policy now: " << policyName(cacheObj.getPolicy()) << ")\n";
    else
        std::cout << "Policy switches: N/A (not in ADAPTIVE mode)\n";
}

void Controller::handleCompareCommand(const std::string& inputCommand, Cache& cacheObj)
{
    (void)cacheObj;                      // COMPARE never touches the main cache
    requireCreated();

    const std::string args = argumentsOf(inputCommand);
    std::vector<std::string> specs;
    if (lowerCase(args) == "all")        // the three PDF workloads + hot -> scan -> hot
    {
        specs.push_back("hot");
        specs.push_back("scan");
        specs.push_back("hotscan");
        specs.push_back("changing");
    }
    else
        specs.push_back(args);

    const policy modes[3] = { policy::FIFO, policy::LRU, policy::ADAPTIVE };
    for (std::size_t s = 0; s < specs.size(); ++s)
    {
        std::string label;
        const Workload workload = buildWorkload(specs[s], label);

        RunSummary results[3];
        for (int m = 0; m < 3; ++m)
            results[m] = runOnFreshCache(modes[m], workload);

        std::cout << "COMPARE " << label << "\n";
        std::cout << "Capacity " << cacheCapacity << ", W=" << rollingWindowSize << ", E=" << testingFreq
                  << "; every policy starts from an empty cache (ADAPTIVE starts as FIFO)\n";
        std::cout << std::left << std::setw(10) << "Policy" << std::right << std::setw(10) << "Requests"
                  << std::setw(8) << "Hits" << std::setw(8) << "Misses" << std::setw(10) << "Hit rate"
                  << std::setw(11) << "Evictions" << std::setw(10) << "Switches"
                  << std::setw(12) << "Evaluations" << "\n";
        for (int m = 0; m < 3; ++m)
        {
            std::cout << std::left << std::setw(10) << policyName(modes[m]) << std::right
                      << std::setw(10) << results[m].requests << std::setw(8) << results[m].hits
                      << std::setw(8) << results[m].misses << std::setw(10) << hitRateText(results[m])
                      << std::setw(11) << results[m].evictions << std::setw(10);
            if (modes[m] == policy::ADAPTIVE)
                std::cout << results[m].policySwitches << std::setw(12) << results[m].evaluations;
            else
                std::cout << "N/A" << std::setw(12) << "N/A";
            std::cout << "\n";
        }

        // Same GET sequence for all three, so comparing hits is the same as comparing hit rates.
        int best = std::max(results[0].hits, std::max(results[1].hits, results[2].hits));
        std::string winners;
        int winnerCount = 0;
        for (int m = 0; m < 3; ++m)
            if (results[m].hits == best)
            {
                winners += (winnerCount++ ? " = " : "");
                winners += policyName(modes[m]);
            }
        if (winnerCount == 3)
            std::cout << "Best hit rate: tie (all three equal)\n";
        else
            std::cout << "Best hit rate: " << winners << "\n";
        if (s + 1 < specs.size())
            std::cout << "\n";
    }
}

// SEED <value> [length] [keys] [SAVE <file>]
//   sets the seed of the built-in generators AND generates a reproducible random GET sequence over
//   keys A, B, C, ... (default 200 requests over 2 x capacity keys, or 12 keys before CREATE).
//   The sequence is kept as "last" (REPLAY last / COMPARE last) and can be saved to a file.
void Controller::handleSeedCommand(const std::string& inputCommand, Cache& cacheObj)
{
    (void)cacheObj;
    const std::vector<std::string> words = splitWords(argumentsOf(inputCommand));
    const char* usage = "usage: SEED <value> [length] [keys] [SAVE <file>]";
    if (words.empty())
        throw std::runtime_error(usage);

    std::uint64_t seed = 0;
    if (!parseSeedValue(words[0], seed))
        throw std::runtime_error(std::string("invalid seed (use a non-negative integer); ") + usage);

    int length = 200;
    int keys = cacheCapacity > 0 ? boundedWorkloadDefault(std::max(2LL, 2LL * cacheCapacity)) : 12;
    std::size_t i = 1;
    int* numbers[2] = { &length, &keys };
    for (int n = 0; n < 2 && i < words.size() && lowerCase(words[i]) != "save"; ++n, ++i)
        if (!parseCount(words[i], *numbers[n]))
            throw std::runtime_error("invalid number '" + words[i] + "' (use a positive integer)");

    std::string savePath;
    if (i < words.size())
    {
        if (lowerCase(words[i]) != "save" || i + 1 >= words.size())
            throw std::runtime_error(usage);
        for (std::size_t j = i + 1; j < words.size(); ++j)
            savePath += (j > i + 1 ? " " : "") + words[j];
    }

    // everything is validated: only now change the state
    Workload generated = WorkloadGenerator::repeatedHotSet(keys, length, seed);
    if (!savePath.empty())
        WorkloadGenerator::toFile(generated, savePath);
    currentSeed = seed;
    lastGeneratedWorkload.swap(generated);

    std::cout << "OK: seed " << seed << "; generated " << length << " GETs over " << keys << " keys (A.."
              << WorkloadGenerator::keyName(keys - 1) << "), stored as 'last'";
    if (!savePath.empty())
        std::cout << ", saved to " << savePath;
    std::cout << "\nThe seed is also used by the hot, hotscan and changing workloads.\n";
}

// ------------------------------------------------------------------ getters

int Controller::getHits() const { return cacheHit; }
int Controller::getMisses() const { return cacheMiss; }
int Controller::getEvictions() const { return removeCount; }
int Controller::getCapacity() const { return cacheCapacity; }
int Controller::getPolicySwitchCount() const { return policyChangeCount; }
int Controller::getEvaluationCount() const { return evaluationCount; }
int Controller::getWindowElementCount() const { return windowElementCount; }
bool Controller::isAdaptiveMode() const { return adaptiveMode; }
std::uint64_t Controller::getSeed() const { return currentSeed; }
const Workload& Controller::getLastGeneratedWorkload() const { return lastGeneratedWorkload; }
