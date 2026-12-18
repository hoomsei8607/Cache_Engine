#ifndef CACHE_ENGINE_WORKLOAD_HPP
#define CACHE_ENGINE_WORKLOAD_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

enum class RequestType
{
    GET
};

struct WorkloadRequest
{
    RequestType type;
    std::string key;
};

typedef std::vector<WorkloadRequest> Workload;

// Generates the three required, GET-only workloads from the project brief.
// Every generator is deterministic for the same arguments and seed.
class WorkloadGenerator
{
public:
    // Repeatedly selects among a fixed set of hot keys.
    static Workload repeatedHotSet(std::size_t hotKeyCount,
                                   std::size_t requestCount,
                                   std::uint64_t seed);

    // Emits one GET for each distinct key, in increasing key order.
    static Workload sequentialScan(std::size_t keyCount);

    // Alternates between two disjoint hot sets. Each phase lasts phaseLength
    // requests (except possibly the final, shorter phase).
    static Workload changingHotSet(std::size_t hotKeyCountPerPhase,
                                   std::size_t requestCount,
                                   std::size_t phaseLength,
                                   std::uint64_t seed);

    // Converts a zero-based key index to a compact stable name: A..Z, AA..AZ.
    static std::string keyName(std::size_t index);
};

#endif
