#include "midi/MidiIO.h"

#ifdef _WIN32
#include "midi/WinMidiInput.h"
#else
#include "RtMidi.h"
#endif
#include "engine/Engine.h"

#include <memory>
#include <vector>

namespace ghovlz {

struct MidiIO::Impl {
#ifdef _WIN32
    WinMidiInput input;
#else
    std::unique_ptr<RtMidiIn> input;
#endif
    MidiCCQueue controls;
    std::atomic<int> noteOns{0};
};

MidiIO::MidiIO() : impl_(new Impl) {}

MidiIO::~MidiIO() {
    close();
    delete impl_;
}

std::vector<std::string> MidiIO::inputPorts() {
#ifdef _WIN32
    return impl_->input.ports();
#else
    std::vector<std::string> ports;
    try {
        if (!impl_->input) impl_->input = std::make_unique<RtMidiIn>(RtMidi::UNSPECIFIED, "GHOVLZ DAW");
        const auto count = impl_->input->getPortCount();
        for (unsigned i = 0; i < count; ++i) ports.push_back(impl_->input->getPortName(i));
    } catch (const RtMidiError&) {
        ports.clear();
    }
    return ports;
#endif
}

void MidiIO::receive(void* owner,uint8_t status,uint8_t key,uint8_t value) noexcept {
    auto* self=static_cast<MidiIO*>(owner);
    if((status&0xf0)==0xb0)self->impl_->controls.push(status,key,value);
    if((status&0xf0)==0x90 && value)self->impl_->noteOns.fetch_add(1,std::memory_order_relaxed);
    if(auto* e=self->engine_.load(std::memory_order_acquire))e->pushMidi(0,status,key,value);
}

bool MidiIO::open(unsigned index) {
    close();
#ifdef _WIN32
    if(!impl_->input.open(index,receive,this)){
        port_=impl_->input.ports().empty()?"No MIDI input":"MIDI unavailable";
        return false;
    }
    port_=impl_->input.name();
    index_=impl_->input.index();
    return true;
#else
    try {
        impl_->input = std::make_unique<RtMidiIn>(RtMidi::UNSPECIFIED, "GHOVLZ DAW");
        if (index >= impl_->input->getPortCount()) {
            port_ = "No MIDI input";
            return false;
        }
        port_ = impl_->input->getPortName(index);
        impl_->input->ignoreTypes(true, true, true);
        impl_->input->setCallback([](double, std::vector<unsigned char>* message, void* user) {
            if(!message || message->empty())return;
            const auto* m=message->data();
            if((m[0]&0xf0)==0xd0 && message->size()==2 && m[1]<128)
                receive(user,m[0],m[1],0);
            else if(message->size()==3 && m[0]>=0x80 && m[0]<0xf0 && m[1]<128 && m[2]<128)
                receive(user,m[0],m[1],m[2]);
        }, this);
        impl_->input->openPort(index);
        if (!impl_->input->isPortOpen()) {
            close();
            port_ = "MIDI unavailable";
            return false;
        }
        index_ = static_cast<int>(index);
        return true;
    } catch (const RtMidiError&) {
        close();
        port_ = "MIDI unavailable";
        return false;
    }
#endif
}

bool MidiIO::checkPort(bool rescan) {
#ifdef _WIN32
    if(!rescan && !impl_->input.removalPending())return false;
    const auto result=impl_->input.refresh();
    if(result==WinMidiInput::Change::Lost){
        clearInput();
        if(auto* engine=engine_.load(std::memory_order_acquire))engine->silenceMidi();
    }
    if(result!=WinMidiInput::Change::None || index_!=impl_->input.index()){
        port_=impl_->input.name();
        index_=impl_->input.index();
        return true;
    }
#else
    (void)rescan;
#endif
    return false;
}

bool MidiIO::popCC(MidiCC& out) noexcept { return impl_->controls.pop(out); }

void MidiIO::poll() {
    // The driver delivers messages via a callback.
    notes_ = impl_->noteOns.exchange(0, std::memory_order_relaxed);
}

void MidiIO::close() {
#ifdef _WIN32
    impl_->input.close();
#else
    if(!impl_->input)return;
    try {
        impl_->input->closePort();
    } catch (const RtMidiError&) {
    }
    impl_->input.reset();
#endif
    clearInput();
}
void MidiIO::clearInput(){
    impl_->controls.reset();
    impl_->noteOns.store(0, std::memory_order_relaxed);
    notes_ = 0;
    index_ = -1;
    port_.clear();
}

} // namespace ghovlz
