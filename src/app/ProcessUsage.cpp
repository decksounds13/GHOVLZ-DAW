#include "app/ProcessUsage.h"
#include <algorithm>
#include <chrono>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef PSAPI_VERSION
#define PSAPI_VERSION 2
#endif
#include <windows.h>
#include <psapi.h>
#elif defined(__linux__)
#include <cstdio>
#include <time.h>
#include <unistd.h>
#endif

namespace ghovlz {
#if defined(_WIN32) || defined(__linux__)
namespace {
// Cumulative user + kernel time in seconds, across all threads of this process.
double readCounters(ProcessUsage& usage, double& processors) {
#ifdef _WIN32
    const auto process=GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS_EX bytes{};
    bytes.cb=sizeof(bytes);
    if(GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&bytes),bytes.cb)) {
        usage.residentBytes=bytes.WorkingSetSize;
        usage.privateBytes=bytes.PrivateUsage;
    }
    processors=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    FILETIME created{},exited{},kernel{},user{};
    if(!GetProcessTimes(process,&created,&exited,&kernel,&user)) return -1;
    const auto ticks=[](FILETIME t) {return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
    return double(ticks(kernel)+ticks(user))*1.e-7;
#else
    // statm is a single short line. Its second field is RSS in pages.
    if(auto* file=std::fopen("/proc/self/statm","r")) {
        unsigned long long total=0,resident=0;
        const long pageSize=sysconf(_SC_PAGESIZE);
        if(std::fscanf(file,"%llu %llu",&total,&resident)==2 && pageSize>0)
            usage.residentBytes=resident*uint64_t(pageSize);
        std::fclose(file);
    }
    processors=double(sysconf(_SC_NPROCESSORS_ONLN));
    timespec time{};
    if(clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&time)!=0) return -1;
    return double(time.tv_sec)+double(time.tv_nsec)*1.e-9;
#endif
}
} // namespace
#endif

ProcessUsage processUsage() {
#if defined(_WIN32) || defined(__linux__)
    using Clock=std::chrono::steady_clock;
    static Clock::time_point last{};
    static double previous=-1;
    static ProcessUsage cached;
    const auto now=Clock::now();
    if(last!=Clock::time_point{} && now-last<std::chrono::milliseconds(750)) return cached;

    ProcessUsage usage;
    double processors=0;
    const double current=readCounters(usage,processors);
    const double elapsed=std::chrono::duration<double>(now-last).count();
    if(previous>=0 && current>=previous && processors>0 && elapsed>0)
        usage.cpuPercent=std::clamp(100.*(current-previous)/(processors*elapsed),0.,100.);
    previous=current;
    last=now;
    cached=usage;
    return cached;
#else
    return {};
#endif
}
} // namespace ghovlz
