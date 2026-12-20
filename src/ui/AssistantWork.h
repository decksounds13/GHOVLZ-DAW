#pragma once
#include "ui/EditPlan.h"
#include "ui/MidiPlan.h"
#include "ui/Rebuild.h"
#include <cstdint>
#include <memory>

namespace ghovlz {
enum SoundMode { NewChain, NewPatch, EditRack, WriteMidi, RebuildMix };
struct RebuildTake {
    RebuildInput input;
    RebuildRecipe recipe;
    RebuildPlan plan;
    int edits=0;
};
using RebuildPtr=std::shared_ptr<const RebuildTake>;
struct SoundJob {
    uint64_t revision=0;
    SoundMode mode=NewChain;
    std::string text;
    std::vector<DeviceState> base;
    MidiSpec spec;
    MidiPlan seed;
    RebuildPtr take;
    std::string request(const std::string& model) const;
};
struct SoundReply {
    uint64_t revision=0;
    AgentPlan plan;
    MidiPlan midi;
    std::string error;
    RebuildPtr take;
};
SoundReply decodeSoundJob(const SoundJob& job,const std::string& body);
SoundReply exampleSoundJob(const SoundJob& job);
std::string rebuildRequest(const SoundJob&,const std::string& model);
SoundReply rebuildReply(const SoundJob&,const std::string& response,bool offline);

struct SoundDraft {
    SoundMode mode=NewChain;
    struct Previous {
        AgentPlan plan;
        MidiPlan midi;
        std::vector<std::string> history;
        bool demo=false;
        RebuildPtr take;
    };
    std::vector<Previous> previous;
    RebuildPtr source,take;
    std::shared_ptr<Media> reference;
    std::string sourceName,keySource;
    bool studio=false;
    bool priorDemo=false;
    AgentPlan plan;
    MidiPlan midi, seed;
    MidiSpec spec;
    std::vector<DeviceState> original;
    std::vector<std::string> layout, linked, history;
    std::string prompt,target,message,linkedTrack;
    bool configured=false,typing=false,replace=false,pending=false,busy=false,demo=false;
    int inspect=-1,offset=0,first=0,scope=0,drumMap=0;
    bool onTrack=false,previewPending=false,previewBusy=false;
    double startQ=0;
    uint64_t revision=0,listenTicket=0;
    bool hasPreview() const {return !plan.devices.empty() || !midi.notes.empty() || bool(take);}
    void stopListen() {++listenTicket;previewPending=previewBusy=false;}
    void invalidate();
    void resetConversation();
    SoundJob job() const;
    void accept(SoundReply result);
    void remember(const std::string& text);
};
} // namespace ghovlz
