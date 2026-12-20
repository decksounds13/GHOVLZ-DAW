#pragma once
#include "model/Project.h"
#include <array>
#include <deque>
#include <future>
#include <memory>
#include <stop_token>
#include <string>

namespace ghovlz {
struct Media;

// UI-owned state. A worker takes only immutable sound, rate and tempo data.
// At most one render runs. New requests replace the pending one.
struct LibraryAudition {
    struct Clip {
        int id=-1, rate=0;
        double bpm=0;
        std::shared_ptr<const Media> audio;
        std::array<float,96> peaks{};
        float wetStart=0;
        DeviceState resolved;
        std::string error,path;
    };
    bool automatic=true, focused=false;
    int level=75;
    int id=-1;
    bool picker=false, pending=false, playing=false;
    int rate=0;
    double bpm=0;
    std::string query,path;
    bool wave=false;
    std::deque<Clip> cache;
    std::future<Clip> worker;
    std::stop_source cancel;

    bool active() const {return pending || playing;}
    ~LibraryAudition() {cancel.request_stop();}
};
} // namespace ghovlz
