#pragma once
#include <memory>
#include <string>

namespace ghovlz {
class Studio;

// UI thread only. No handles are opened until an explicit --control launch.
class LocalControl {
public:
    LocalControl();
    ~LocalControl();
    bool start();
    void poll(Studio& studio,bool busy=false);
    std::string dispatch(Studio& studio,const std::string& request,bool busy=false);
private:
    struct State;
    std::unique_ptr<State> state;
};
}
