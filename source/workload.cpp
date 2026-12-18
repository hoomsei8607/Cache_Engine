#include "../header/workload.hpp"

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
