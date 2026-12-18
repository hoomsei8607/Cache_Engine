#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace
{
    void writeRecency(std::ostream& out)
    {
        for (int i = 1; i <= 300; ++i)
            out << "GET A\nGET K" << i << '\n';
    }

    void writeFifo(std::ostream& out)
    {
        const char* keys[] = {"1", "2", "3", "4", "1", "2", "5", "1", "2", "3", "4", "5"};
        for (int repeat = 0; repeat < 50; ++repeat)
            for (const char* key : keys)
                out << "GET " << key << '\n';
    }
}

int main()
{
    try
    {
        std::filesystem::create_directories("examples/generated");
        std::ofstream recency("examples/generated/recency.txt");
        std::ofstream fifo("examples/generated/fifo.txt");
        std::ofstream phases("examples/generated/phases.txt");
        if (!recency || !fifo || !phases)
            throw std::runtime_error("Could not open workload files");

        writeRecency(recency);
        writeFifo(fifo);
        writeFifo(phases);
        writeRecency(phases);
        writeFifo(phases);

        recency.close();
        fifo.close();
        phases.close();
        if (!recency || !fifo || !phases)
            throw std::runtime_error("Could not write workload files");
        std::cout << "Workloads written to examples/generated/\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
