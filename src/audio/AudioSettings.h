#pragma once

#include <string>
#include <vector>
#include <algorithm>
#include <array>
#include <sstream>
#include <string_view>

namespace ghovlz {

struct AudioSettings {
    std::string backend = "wasapi";
    std::string device;
    int sampleRate = 48000;
    int frames = 256;
    bool exclusive = false;
    // Empty IDs follow system defaults. "off" explicitly disables capture.
    std::string outputId,inputId;
    // ASIO selects one duplex driver by CLSID. Pairs are zero based.
    int asioInput=0,asioOutput=0;
    bool alignTakes=true,fastMonitor=true;
    bool operator==(const AudioSettings&) const = default;
};

struct AudioEndpoint {
    std::string id,name;
};

struct AsioRuntime {
    int frames=0,inputs=0,outputs=0;
    int inputLatency=-1,outputLatency=-1;
    int roundTrip() const {
        return inputLatency>=0 && outputLatency>=0 ? inputLatency+outputLatency : -1;
    }
};

struct AudioDevices {
    bool asioAvailable=false;
    std::vector<AudioEndpoint> drivers;
    std::vector<AudioEndpoint> outputs{{"","System default"}};
    std::vector<AudioEndpoint> inputs{{"","System default"},{"off","Off (playback only)"}};
    static std::string label(const std::vector<AudioEndpoint>& list,const std::string& id) {
        for(const auto& d:list) if(d.id==id) return d.name;
        return "Unavailable device";
    }
    static std::string step(const std::vector<AudioEndpoint>& list,const std::string& id,int direction) {
        const int n=int(list.size());
        for(int i=0;i<n;++i) if(list[i].id==id) return list[(i+(direction<0?-1:1)+n)%n].id;
        return {};
    }
};

inline constexpr std::array audioRates{44100,48000,88200,96000};
inline constexpr std::array audioBuffers{64,128,256,512,1024,2048};
inline bool asioId(const std::string& s) {
    if(s.size()!=38 || s.front()!='{' || s.back()!='}') return false;
    for(size_t i=1;i+1<s.size();++i) {
        if(i==9 || i==14 || i==19 || i==24) { if(s[i]!='-') return false; }
        else if(std::string_view("0123456789ABCDEFabcdef").find(s[i])==std::string_view::npos) return false;
    }
    return true;
}
inline bool validAudioChoice(const AudioSettings& setting) {
    auto validId=[](const std::string& id) {
        return id.empty() || (id.size()<=20 && id.find_first_not_of("0123456789")==std::string::npos);
    };
    if(setting.backend=="asio") {
        if(!asioId(setting.device) || setting.asioInput< -1 || setting.asioInput>=64 ||
           setting.asioOutput<0 || setting.asioOutput>=64) return false;
    } else if(setting.backend!="wasapi" && setting.backend!="fake") return false;
    return std::find(audioRates.begin(),audioRates.end(),setting.sampleRate)!=audioRates.end() &&
        std::find(audioBuffers.begin(),audioBuffers.end(),setting.frames)!=audioBuffers.end() &&
        validId(setting.outputId) && (setting.inputId=="off" || validId(setting.inputId));
}
inline std::string audioChoiceText(const AudioSettings& setting) {
    if(setting.backend=="asio")
        return "GHOVLZ_AUDIO 2 asio "+setting.device+" "+std::to_string(setting.sampleRate)+" "+
          std::to_string(setting.frames)+" "+std::to_string(setting.asioInput)+" "+
          std::to_string(setting.asioOutput)+" "+std::to_string(setting.alignTakes)+" "+
          std::to_string(setting.fastMonitor)+" "+(setting.outputId.empty()?"default":setting.outputId)+" "+
          (setting.inputId.empty()?"default":setting.inputId)+"\n";
    return "GHOVLZ_AUDIO 1 "+std::to_string(setting.sampleRate)+" "+std::to_string(setting.frames)+" "+
        (setting.outputId.empty()?"default":setting.outputId)+" "+
        (setting.inputId.empty()?"default":setting.inputId)+"\n";
}
inline bool readAudioChoice(const std::string& data,AudioSettings& result) {
    AudioSettings choice;
    std::istringstream in(data);
    std::string tag,extra;
    int version;
    if(!(in>>tag>>version) || tag!="GHOVLZ_AUDIO") return false;
    if(version==2) {
        if(!(in>>choice.backend>>choice.device>>choice.sampleRate>>choice.frames>>choice.asioInput
            >>choice.asioOutput>>choice.alignTakes>>choice.fastMonitor) || choice.backend!="asio") return false;
    } else if(version!=1 || !(in>>choice.sampleRate>>choice.frames)) return false;
    if(!(in>>choice.outputId>>choice.inputId) || (in>>extra)) return false;
    if(choice.outputId=="default") choice.outputId.clear();
    if(choice.inputId=="default") choice.inputId.clear();
    if(!validAudioChoice(choice)) return false;
    result=choice;
    return true;
}

enum class AudioChange { Applied, Restored, Offline, Invalid };
template<typename Open>
AudioChange applyAudioChoice(const AudioSettings& previous,const AudioSettings& choice,Open open) {
    if(!validAudioChoice(choice)) return AudioChange::Invalid;
    if(open(choice)) return AudioChange::Applied;
    if(choice!=previous && open(previous)) return AudioChange::Restored;
    return AudioChange::Offline;
}

class Engine;

// In-process device used by tests and by the app when backend == "fake".
class FakeBackend {
public:
    bool open(Engine* engine, const AudioSettings& settings);
    void close();
    void pump(const float* input);
    void noteStopped();
    bool recover();
    bool needsReopen() const { return needsReopen_; }
    int sampleRate() const { return settings_.sampleRate; }
    int frames() const { return settings_.frames; }
    const std::string& backendName() const { return settings_.backend; }

private:
    Engine* engine_ = nullptr;
    AudioSettings settings_;
    std::vector<float> output_;
    bool needsReopen_ = false;
};

} // namespace ghovlz
