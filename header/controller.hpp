#ifndef CACHE_ENGINE_CONTROLLER_HPP
#define CACHE_ENGINE_CONTROLLER_HPP

#include <cstdint>
#include <string>
#include "cache.hpp"
#include "workload.hpp"

// Result of running one workload (all numbers are for that run only).
struct RunSummary
{
    int requests = 0;
    int gets = 0;
    int puts = 0;
    int removes = 0;
    int hits = 0;
    int misses = 0;
    int evictions = 0;
    int policySwitches = 0;
    int evaluations = 0;
};

class Controller
{
    public:
        Controller();
        ~Controller();
        Controller(const Controller&) = delete;
        Controller& operator=(const Controller&) = delete;

        void handlePutCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleGetCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleCreateCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleRemoveCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleDisplayCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleStatsCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleModeCommand(const std::string& inputCommand, Cache& cacheObj, policy chosenPolicy);
        void handleReplayCommand(const std::string& inputCommand, Cache& cacheObj);   
        void handleCompareCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleSeedCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleClearCommand(const std::string& inputCommand, Cache& cacheObj);

        void testChangingPolicy(Cache& cacheObj); 

        void changeCacheCapacity(int newCapacity, Cache& cacheObj);


        bool processPut(Cache& cacheObj, const std::string& key, const std::string& value,
                        std::string& evictedKey);

        bool processGet(Cache& cacheObj, const std::string& key, bool loadOnMiss,
                        std::string* valueOut = nullptr);

        void setAdaptiveParameters(int windowSize, int evaluationInterval);

        // Runs the requests in order on cacheObj (GET is read-through: a miss loads the key,
        // exactly like the shadow caches). Returns the deltas of this run only.
        RunSummary runWorkload(Cache& cacheObj, const Workload& workload);

        // Runs the workload on a brand-new Controller + Cache (same capacity, W and E,
        // empty start) with the given mode. This object is not modified.
        RunSummary runOnFreshCache(policy mode, const Workload& workload) const;

        std::uint64_t getSeed() const;
        const Workload& getLastGeneratedWorkload() const;

        int getHits() const;
        int getMisses() const;
        int getEvictions() const;                 
        int getCapacity() const;
        int getPolicySwitchCount() const;
        int getEvaluationCount() const;
        int getWindowElementCount() const;
        bool isAdaptiveMode() const;

    private:
        //main cache
        int cacheHit = 0;
        int cacheMiss = 0;
        int removeCount = 0;          //(manual REMOVE is not counted)
        int cacheCapacity = 0;        // 0 = CREATE has not been called yet
        int policyChangeCount = 0;

        //policy adapting related parameters
        int rollingWindowSize = 100;       // W
        int testingFreq = 25;              // E
        int requestsLeftTillTest = 100;    // GETs left until the next evaluation (starts at W)

        //shadow caches (evaluation only: their hits, misses and evictions never touch the main stats)
        Cache shadowFIFO;
        Cache shadowLRU;

        //get requests history as a link list (oldest key at the header, newest at the tail)
        Node* WindowHeaderNode = nullptr;
        Node* WindowTailNode = nullptr;
        int windowElementCount = 0;

        // adaptive bookkeeping
        bool adaptiveMode = false;         // true after MODE ADAPTIVE; the cache itself runs FIFO or LRU
        int evaluationCount = 0;
        int lastFifoHits = 0;
        int lastLruHits = 0;
        int lastEvaluatedRequests = 0;

        // workloads: SEED sets the seed of the built-in generators and stores the last generated sequence
        std::uint64_t currentSeed = 1;
        Workload lastGeneratedWorkload;

        void requireCreated() const;
        void applyMode(Cache& cacheObj, policy chosenPolicy);
        // "hot [..]", "scan [..]", "hotscan [..]", "changing [..]", "last" or a workload file path
        Workload buildWorkload(const std::string& args, std::string& label) const;
        void resetStatistics();
        bool insertNewKey(Cache& cacheObj, const std::string& key, const std::string& value,
                          std::string& evictedKey);
        void recordGetForAdaptation(Cache& cacheObj, const std::string& key);
        bool simulateShadowGet(Cache& shadow, const std::string& key);
        void pushWindowKey(const std::string& key);
        void popWindowFront();
        void clearWindow();
};

#endif
