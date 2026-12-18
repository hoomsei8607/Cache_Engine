#ifndef CACHE_ENGINE_WORKLOAD_HPP
#define CACHE_ENGINE_WORKLOAD_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

enum class RequestType
{
    GET,
    PUT,
    REMOVE
};

struct WorkloadRequest
{
    RequestType type;
    std::string key;
    std::string value;   // only used by PUT (empty for GET / REMOVE)
};

typedef std::vector<WorkloadRequest> Workload;

// Generates the three required, GET-only workloads from the project brief
// (plus hot -> scan -> hot), and reads / writes workload files.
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

    // hotRequests random GETs on hotKeyCount keys, then one GET for each of
    // scanKeyCount NEW keys (they never overlap the hot keys), then hotRequests
    // random GETs on the hot keys again. Shows how a scan hurts the hot set.
    static Workload hotScanHot(std::size_t hotKeyCount,
                               std::size_t hotRequests,
                               std::size_t scanKeyCount,
                               std::uint64_t seed);

    // Text file, one request per line:  GET <key> | PUT <key> <value> | REMOVE <key>
    // Blank lines and lines starting with '#' are ignored. Throws
    // std::runtime_error (with file:line) when the file is missing or malformed.
    static Workload fromFile(const std::string& path);
    static void toFile(const Workload& workload, const std::string& path);

    // Converts a zero-based key index to a compact stable name: A..Z, AA..AZ.
    static std::string keyName(std::size_t index);
};

#endif
