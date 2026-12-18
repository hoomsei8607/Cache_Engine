#include <string>
#include "cache.hpp"
class Controller
{
    public:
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

        void changeCacheCapacity(int newCapacity);
    private:
        //main cache
        int cacheHit = 0;
        int cacheMiss = 0;
        int removeCount = 0;
        int cacheCapacity = 0;
        int policyChangeCount = 0;

        //policy adapting related parameters
        int rollingWindowSize = 100;
        int testingFreq = 25;
        int requestsLeftTillTest = 100;

        //shadow caches

        //get requests history as a link list
        Node* WindowHeaderNode;
        Node* WindowTailNode;
        int windowElementCount;
        
};