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
        void handleModeCommand(const std::string& inputCommand, Cache& cacheObj, policy choosenPolicy);
        void handleReplayCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleCompareCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleSeedCommand(const std::string& inputCommand, Cache& cacheObj);
        void handleClearCommand(const std::string& inputCommand, Cache& cacheObj);

        void changeCacheCapacity(int newCapacity);
    private:
        int cacheHit;
        int cacheMiss;
        int removeCount;
        int cacheCapacity;
        int policyChangeCount;

}