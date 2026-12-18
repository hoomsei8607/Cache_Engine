#ifndef CACHE_ENGINE_CACHE_HPP
#define CACHE_ENGINE_CACHE_HPP

#include <string>
#include <unordered_map>

struct Node
{
    Node* next = nullptr;
    Node* previous = nullptr;
    // Independent insertion order, retained while the active list follows LRU.
    Node* insertionNext = nullptr;
    Node* insertionPrevious = nullptr;

    // data
    std::string key;
    std::string value;

    unsigned long long insertOrder = 0;
};

enum class policy {FIFO, LRU, ADAPTIVE};

//   headerNode <-> newest / MRU <-> ... <-> oldest / LRU <-> tailNode
//
// headerNode and tailNode are sentinels: they hold no data and are never in
// the index. Their insertion links also delimit the insertion-order list.
//
class Cache
{
    public:
        Cache();

        Node* getHeaderNode() const;   // sentinel in front of the newest / MRU entry
        Node* getTailNode() const;     // sentinel behind the oldest / LRU entry
        int getCurrentCount() const;
        bool doesKeyExit(const std::string& key) const;   

        bool getKeysValue(const std::string& key, std::string& value);

        void changeKeysValue(const std::string& key, const std::string& value);

        void makeNodeHighProiority(const std::string& key);

        void addNewElement(const std::string& key, const std::string& value);

        bool DelElement(const std::string& key);

        std::string evictVictim();

        void clear();                       

        policy getPolicy() const;
        void setPolicy(policy newPolicy);

        bool checkInvariants() const;       // used by the automated tests

        ~Cache();
        Cache(const Cache&) = delete;
        Cache& operator=(const Cache&) = delete;

    private:
        Node* headerNode;
        Node* tailNode;
        int elements;
        policy curpolicy;

        std::unordered_map<std::string, Node*> index;   
        unsigned long long nextInsertOrder;

        Node* findNode(const std::string& key) const;
        void linkAfterHeader(Node* node);   
        void unlink(Node* node);
        void linkInsertionAfterHeader(Node* node);
        void unlinkInsertion(Node* node);
        void moveToFront(Node* node);
        void restoreInsertionOrder();
};

#endif
