#include "../header/workload.hpp"

#include <cctype>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace
{
    // SplitMix64 gives the workload a stable PRNG independent of a library's
    // std::uniform_int_distribution implementation.
    class StableRandom
    {
    public:
        explicit StableRandom(std::uint64_t seed) : state(seed) {}

        std::size_t below(std::size_t bound)
        {
            if (bound == 0)
                throw std::invalid_argument("random bound must be positive");

            const std::uint64_t range = static_cast<std::uint64_t>(bound);
            const std::uint64_t threshold = (0 - range) % range;
            std::uint64_t value;
            do
            {
                value = next();
            } while (value < threshold);
            return static_cast<std::size_t>(value % range);
        }

    private:
        std::uint64_t state;

        std::uint64_t next()
        {
            std::uint64_t value = (state += UINT64_C(0x9E3779B97F4A7C15));
            value = (value ^ (value >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
            value = (value ^ (value >> 27)) * UINT64_C(0x94D049BB133111EB);
            return value ^ (value >> 31);
        }
    };

    void requirePositive(std::size_t value, const char* message)
    {
        if (value == 0)
            throw std::invalid_argument(message);
    }

    WorkloadRequest makeGet(std::size_t keyIndex)
    {
        WorkloadRequest request;
        request.type = RequestType::GET;
        request.key = WorkloadGenerator::keyName(keyIndex);
        return request;
    }

    std::string trim(const std::string& text)
    {
        std::size_t begin = 0;
        std::size_t end = text.size();
        while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
        while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
        return text.substr(begin, end - begin);
    }

    // "first rest of line" -> first, rest (both trimmed)
    void splitFirstWord(const std::string& text, std::string& first, std::string& rest)
    {
        std::size_t i = 0;
        while (i < text.size() && !std::isspace(static_cast<unsigned char>(text[i]))) ++i;
        first = text.substr(0, i);
        rest = trim(text.substr(i));
    }
}

Workload WorkloadGenerator::repeatedHotSet(std::size_t hotKeyCount,
                                           std::size_t requestCount,
                                           std::uint64_t seed)
{
    requirePositive(hotKeyCount, "hot key count must be positive");
    StableRandom random(seed);
    Workload workload;
    workload.reserve(requestCount);
    for (std::size_t i = 0; i < requestCount; ++i)
        workload.push_back(makeGet(random.below(hotKeyCount)));
    return workload;
}

Workload WorkloadGenerator::sequentialScan(std::size_t keyCount)
{
    Workload workload;
    workload.reserve(keyCount);
    for (std::size_t i = 0; i < keyCount; ++i)
        workload.push_back(makeGet(i));
    return workload;
}

Workload WorkloadGenerator::changingHotSet(std::size_t hotKeyCountPerPhase,
                                           std::size_t requestCount,
                                           std::size_t phaseLength,
                                           std::uint64_t seed)
{
    requirePositive(hotKeyCountPerPhase, "hot key count per phase must be positive");
    requirePositive(phaseLength, "phase length must be positive");
    if (hotKeyCountPerPhase > std::numeric_limits<std::size_t>::max() / 2)
        throw std::invalid_argument("hot key count is too large");

    const std::size_t secondSetStart = hotKeyCountPerPhase;
    StableRandom random(seed);
    Workload workload;
    workload.reserve(requestCount);
    for (std::size_t i = 0; i < requestCount; ++i)
    {
        const std::size_t phase = i / phaseLength;
        const std::size_t offset = random.below(hotKeyCountPerPhase);
        const std::size_t keyIndex = (phase % 2 == 0 ? 0 : secondSetStart) + offset;
        workload.push_back(makeGet(keyIndex));
    }
    return workload;
}

std::string WorkloadGenerator::keyName(std::size_t index)
{
    std::string name;
    for (;;)
    {
        const std::size_t digit = index % 26;
        name.insert(name.begin(), static_cast<char>('A' + digit));
        if (index < 26)
            break;
        index = index / 26 - 1;
    }
    return name;
}

Workload WorkloadGenerator::hotScanHot(std::size_t hotKeyCount,
                                       std::size_t hotRequests,
                                       std::size_t scanKeyCount,
                                       std::uint64_t seed)
{
    requirePositive(hotKeyCount, "hot key count must be positive");
    StableRandom random(seed);
    Workload workload;
    workload.reserve(hotRequests * 2 + scanKeyCount);
    for (std::size_t i = 0; i < hotRequests; ++i)               // 1) warm the hot set
        workload.push_back(makeGet(random.below(hotKeyCount)));
    for (std::size_t i = 0; i < scanKeyCount; ++i)              // 2) one-shot keys, never seen before
        workload.push_back(makeGet(hotKeyCount + i));
    for (std::size_t i = 0; i < hotRequests; ++i)               // 3) the hot set again
        workload.push_back(makeGet(random.below(hotKeyCount)));
    return workload;
}

Workload WorkloadGenerator::fromFile(const std::string& path)
{
    std::ifstream in(path.c_str());
    if (!in)
        throw std::runtime_error("cannot open workload file: " + path);

    Workload workload;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(in, line))
    {
        ++lineNumber;
        const std::string text = trim(line);
        if (text.empty() || text[0] == '#')
            continue;

        const std::string where = path + ":" + std::to_string(lineNumber) + ": ";
        std::string word, rest;
        splitFirstWord(text, word, rest);
        for (std::size_t i = 0; i < word.size(); ++i)
            word[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[i])));

        std::string key, value;
        splitFirstWord(rest, key, value);
        if (key.empty())
            throw std::runtime_error(where + "missing key");

        WorkloadRequest request;
        request.key = key;
        if (word == "GET" || word == "REMOVE")
        {
            if (!value.empty())
                throw std::runtime_error(where + word + " takes exactly one key");
            request.type = (word == "GET") ? RequestType::GET : RequestType::REMOVE;
        }
        else if (word == "PUT")
        {
            if (value.empty())
                throw std::runtime_error(where + "PUT needs a key and a value");
            request.type = RequestType::PUT;
            request.value = value;
        }
        else
            throw std::runtime_error(where + "unknown request '" + word + "' (use GET, PUT or REMOVE)");
        workload.push_back(request);
    }
    return workload;
}

void WorkloadGenerator::toFile(const Workload& workload, const std::string& path)
{
    std::ofstream out(path.c_str());
    if (!out)
        throw std::runtime_error("cannot write workload file: " + path);
    for (std::size_t i = 0; i < workload.size(); ++i)
    {
        const WorkloadRequest& r = workload[i];
        if (r.type == RequestType::GET)
            out << "GET " << r.key << "\n";
        else if (r.type == RequestType::PUT)
            out << "PUT " << r.key << " " << r.value << "\n";
        else
            out << "REMOVE " << r.key << "\n";
    }
    if (!out)
        throw std::runtime_error("error while writing workload file: " + path);
}
