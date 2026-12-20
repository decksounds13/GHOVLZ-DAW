#pragma once
#include "audio/AudioSettings.h"
#include <memory>

namespace ghovlz {
class Engine;

class AsioBackend {
public:
    AsioBackend();
    ~AsioBackend();
    AsioBackend(const AsioBackend&) = delete;
    AsioBackend& operator=(const AsioBackend&) = delete;
    static void enumerate(AudioDevices&);
    std::string open(Engine*,const AudioSettings&,void* owner);
    void close();
    bool needsReopen() const;
    bool refreshLatency();
    bool showPanel();
    const AsioRuntime& state() const {return state_;}
    const std::string& name() const {return name_;}
    bool hasInput() const {return hasInput_;}
#ifdef GHOVLZ_ASIO_TEST
    // Tests exercise the real callback and driver lifecycle without COM registration.
    std::string testDriver(void*,Engine*,const AudioSettings&);
#endif
private:
    struct Host;
    std::unique_ptr<Host> host_;
    std::string start(Engine*,const AudioSettings&,void*);
    std::string name_;
    AsioRuntime state_;
    bool hasInput_=false;
};
}
