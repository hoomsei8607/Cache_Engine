#include "../header/cache.hpp"

#include <stdexcept>

Cache::Cache()
    : headerNode(new Node()), tailNode(new Node()), elements(0),
      curpolicy(policy::FIFO), nextInsertOrder(0)
{
    headerNode->next = tailNode;
    tailNode->previous = headerNode;
    headerNode->insertionNext = tailNode;
    tailNode->insertionPrevious = headerNode;
}

Cache::~Cache()
{
    clear();
    delete headerNode;
    delete tailNode;
}

// ---------------------------------------------------------------- accessors

Node* Cache::getHeaderNode() const { return headerNode; }

Node* Cache::getTailNode() const { return tailNode; }

int Cache::getCurrentCount() const { return elements; }

policy Cache::getPolicy() const { return curpolicy; }

bool Cache::doesKeyExit(const std::string& key) const
{
    return findNode(key) != nullptr;
}

// ------------------------------------------------------- private list helpers

Node* Cache::findNode(const std::string& key) const
{
    std::unordered_map<std::string, Node*>::const_iterator it = index.find(key);
    return it == index.end() ? nullptr : it->second;
}

void Cache::linkAfterHeader(Node* node)
{
    node->previous = headerNode;
    node->next = headerNode->next;
    headerNode->next->previous = node;
    headerNode->next = node;
}

void Cache::unlink(Node* node)
{
    node->previous->next = node->next;
    node->next->previous = node->previous;
    node->next = nullptr;
    node->previous = nullptr;
}

void Cache::linkInsertionAfterHeader(Node* node)
{
    node->insertionPrevious = headerNode;
    node->insertionNext = headerNode->insertionNext;
    headerNode->insertionNext->insertionPrevious = node;
    headerNode->insertionNext = node;
}

void Cache::unlinkInsertion(Node* node)
{
    node->insertionPrevious->insertionNext = node->insertionNext;
    node->insertionNext->insertionPrevious = node->insertionPrevious;
    node->insertionNext = nullptr;
    node->insertionPrevious = nullptr;
}

void Cache::moveToFront(Node* node)
{
    if (headerNode->next == node)
        return;                         // already the MRU entry
    unlink(node);
    linkAfterHeader(node);
}

void Cache::restoreInsertionOrder()
{
    // The second list always preserves insertion order, even during LRU use.
    Node* previous = headerNode;
    for (Node* node = headerNode->insertionNext; node != tailNode; node = node->insertionNext)
    {
        previous->next = node;
        node->previous = previous;
        previous = node;
    }
    previous->next = tailNode;
    tailNode->previous = previous;
}

// ------------------------------------------------------------ cache operations

bool Cache::getKeysValue(const std::string& key, std::string& value)
{
    Node* node = findNode(key);
    if (node == nullptr)
        return false;                   // a miss must not change the order

    value = node->value;
    if (curpolicy == policy::LRU)
        moveToFront(node);
    return true;
}

void Cache::changeKeysValue(const std::string& key, const std::string& value)
{
    Node* node = findNode(key);
    if (node == nullptr)
        throw std::logic_error("Cache::changeKeysValue: key does not exist");

    node->value = value;
    if (curpolicy == policy::LRU)
        moveToFront(node);              
}

void Cache::makeNodeHighProiority(const std::string& key)
{
    Node* node = findNode(key);
    if (node == nullptr)
        throw std::logic_error("Cache::makeNodeHighProiority: key does not exist");

    if (curpolicy == policy::LRU)
        moveToFront(node);
}

void Cache::addNewElement(const std::string& key, const std::string& value)
{
    if (findNode(key) != nullptr)
        throw std::logic_error("Cache::addNewElement: key already exists");

    Node* node = new Node();
    node->key = key;
    node->value = value;
    node->insertOrder = nextInsertOrder++;

    index[key] = node;
    linkAfterHeader(node);
    linkInsertionAfterHeader(node);
    ++elements;
}

bool Cache::DelElement(const std::string& key)
{
    std::unordered_map<std::string, Node*>::iterator it = index.find(key);
    if (it == index.end())
        return false;

    Node* node = it->second;
    unlink(node);
    unlinkInsertion(node);
    index.erase(it);
    delete node;
    --elements;
    return true;
}

std::string Cache::evictVictim()
{
    if (elements == 0)
        throw std::logic_error("Cache::evictVictim: cache is empty");

    Node* victim = tailNode->previous;  
    std::string victimKey = victim->key;
    unlink(victim);
    unlinkInsertion(victim);
    index.erase(victimKey);
    delete victim;
    --elements;
    return victimKey;
}

void Cache::clear()
{
    Node* node = headerNode->next;
    while (node != tailNode)
    {
        Node* following = node->next;
        delete node;
        node = following;
    }
    headerNode->next = tailNode;
    tailNode->previous = headerNode;
    headerNode->insertionNext = tailNode;
    tailNode->insertionPrevious = headerNode;
    index.clear();
    elements = 0;
}

void Cache::setPolicy(policy newPolicy)
{
    if (newPolicy == policy::ADAPTIVE)
        throw std::invalid_argument(
            "Cache::setPolicy: a Cache runs FIFO or LRU; ADAPTIVE is a Controller mode");

    if (newPolicy == curpolicy)
        return;

    if (newPolicy == policy::FIFO)
        restoreInsertionOrder();        // LRU -> FIFO
    curpolicy = newPolicy;              // FIFO -> LRU needs no work
}

bool Cache::checkInvariants() const
{
    if (headerNode->previous != nullptr || tailNode->next != nullptr ||
        headerNode->insertionPrevious != nullptr || tailNode->insertionNext != nullptr)
        return false;

    int count = 0;
    const Node* before = headerNode;
    for (const Node* n = headerNode->next; n != tailNode; n = n->next)
    {
        if (n == nullptr || n->previous != before)
            return false;
        if (findNode(n->key) != n)
            return false;
        if (curpolicy == policy::FIFO && before != headerNode &&
            before->insertOrder <= n->insertOrder)
            return false;               // FIFO list must be newest -> oldest
        before = n;
        ++count;
        if (count > elements)
            return false;               // longer than it should be (or cyclic)
    }
    if (tailNode->previous != before)
        return false;

    if (count != elements || index.size() != static_cast<std::size_t>(elements))
        return false;

    int insertionCount = 0;
    const Node* insertionBefore = headerNode;
    for (const Node* n = headerNode->insertionNext; n != tailNode; n = n->insertionNext)
    {
        if (n == nullptr || n->insertionPrevious != insertionBefore || findNode(n->key) != n)
            return false;
        if (insertionBefore != headerNode && insertionBefore->insertOrder <= n->insertOrder)
            return false;
        insertionBefore = n;
        if (++insertionCount > elements)
            return false;
    }
    return insertionCount == elements && tailNode->insertionPrevious == insertionBefore;
}
