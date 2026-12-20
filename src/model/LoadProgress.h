#pragma once
#include <string>
#include <cstddef>
namespace ghovlz {
// UI-thread only. No project or processor pointers reach the splash thread.
struct LoadProgress {
    using Callback=void(*)(const char*,const std::string&,size_t,size_t);
    inline static thread_local Callback callback=nullptr;
    static void report(const char* phase,const std::string& item={},size_t done=0,size_t count=0){
        if(callback)callback(phase,item,done,count);
    }
};
}
