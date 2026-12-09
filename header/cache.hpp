struct Node
{
    Node* next;
    Node* previous;
    //data
};

enum class policy {FIFO, LRU, ADAPTIVE};

class Cache
{
    public:
        Cache(int capacity);

        Node* getHeaderNode();
        Node* getTailNode();
        int getCurrentCount();
        bool doesKeyExit();

        void changeKeysValue();
        void makeNodeHighProiority();
        void addNewElement();
        void DelElement();
        ~Cache();

    private:
        Node* headerNode;
        Node* tailNode;
        int elements;
        policy curpolicy;
};