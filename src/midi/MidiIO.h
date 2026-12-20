#pragma once

#include "midi/MidiCCQueue.h"
#include <string>
#include <vector>

namespace ghovlz {

class MidiIO {
public:
    MidiIO();
    ~MidiIO();
    MidiIO(const MidiIO&) = delete;
    MidiIO& operator=(const MidiIO&) = delete;

    void setEngine(class Engine* engine) { engine_.store(engine, std::memory_order_release); }
    std::vector<std::string> inputPorts();
    bool open(unsigned index = 0);
    void close();
    void poll();
    bool checkPort(bool rescan);
    bool popCC(MidiCC& out) noexcept;
    int portIndex() const { return index_; }
    const std::string& portName() const { return port_; }
    int pendingNotes() const { return notes_; }

private:
    static void receive(void*,uint8_t,uint8_t,uint8_t) noexcept;
    void clearInput();
    struct Impl;
    Impl* impl_ = nullptr;
    std::atomic<class Engine*> engine_{nullptr};
    std::string port_;
    int index_ = -1;
    int notes_ = 0;
};

} // namespace ghovlz
