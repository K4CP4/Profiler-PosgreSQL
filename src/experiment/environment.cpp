#include "experiment/environment.hpp"

#include <fstream>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>
#include <sys/utsname.h>

#include "version.hpp"

namespace profiler
{

namespace
{

// Zwraca wartość po dwukropku z pierwszej linii zaczynającej się od `key` (format /proc).
std::string proc_value(const char* path, const std::string& key)
{
    std::ifstream file(path);
    for (std::string line; std::getline(file, line);)
    {
        if (line.starts_with(key))
        {
            const auto colon = line.find(':');
            const auto start = line.find_first_not_of(" \t", colon + 1);
            return start == std::string::npos ? std::string{} : line.substr(start);
        }
    }
    return {};
}

} // namespace

nlohmann::json collect_environment()
{
    nlohmann::json environment;

    utsname name{};
    if (uname(&name) == 0)
    {
        environment["hostname"] = name.nodename;
        environment["kernel"] = std::string(name.sysname) + " " + name.release;
    }
    environment["cpu_model"] = proc_value("/proc/cpuinfo", "model name");
    environment["logical_cpus"] = std::thread::hardware_concurrency();
    environment["mem_total"] = proc_value("/proc/meminfo", "MemTotal");
    environment["compiler"] = __VERSION__;
    environment["profiler_version"] = std::string(version());
#ifdef PROFILER_GIT_REVISION
    environment["profiler_git"] = PROFILER_GIT_REVISION;
#endif
#ifdef NDEBUG
    environment["build_type"] = "release";
#else
    environment["build_type"] = "debug";
#endif
    return environment;
}

} // namespace profiler
