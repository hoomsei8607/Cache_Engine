#include "../header/controller.hpp"

#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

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

void Controller::changeCacheCapacity(int newCapacity)
{
    if (newCapacity <= 0)
        throw std::runtime_error("capacity must be a positive integer");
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

    changeCacheCapacity(capacity);
    cacheObj.clear();           // the active policy / mode is kept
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

    if (chosenPolicy == policy::ADAPTIVE)
    {
        adaptiveMode = true;            // keeps whichever policy is active now (FIFO on a fresh cache)
        std::cout << "Mode: ADAPTIVE (active policy: " << policyName(cacheObj.getPolicy()) << ")\n";
    }
    else
    {
        adaptiveMode = false;
        cacheObj.setPolicy(chosenPolicy);
        std::cout << "Mode: " << policyName(chosenPolicy) << "\n";
    }
}

void Controller::handleClearCommand(const std::string& inputCommand, Cache& cacheObj)
{
    (void)inputCommand;
    const int removed = cacheObj.getCurrentCount();
    cacheObj.clear();           // entries and order structures; statistics and the request window stay
    std::cout << "OK (cleared " << removed << " entries)\n";
}

// Workload features: next phase (see ROADMAP.md).
void Controller::handleReplayCommand(const std::string& inputCommand, Cache& cacheObj)
{
    (void)inputCommand;
    (void)cacheObj;
    throw std::runtime_error("REPLAY is not implemented yet");
}

void Controller::handleCompareCommand(const std::string& inputCommand, Cache& cacheObj)
{
    (void)inputCommand;
    (void)cacheObj;
    throw std::runtime_error("COMPARE is not implemented yet");
}

void Controller::handleSeedCommand(const std::string& inputCommand, Cache& cacheObj)
{
    (void)inputCommand;
    (void)cacheObj;
    throw std::runtime_error("SEED is not implemented yet");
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
