#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ghovlz {

enum class TrackType { Audio, Midi, Group, Return, Master };
enum class InputSource { Stereo, Left, Right, Sum };
enum class Monitoring { Auto, In, Off };

inline int inputChannel(InputSource source,int side) {
    return source==InputSource::Left?0:source==InputSource::Right?1:side;
}
// A mono side is copied at unity. Average the pair only on explicit request.
inline float inputSample(InputSource source,const float* frame,int channels,int side) {
    if(channels==1) return frame[0];
    if(source==InputSource::Sum) return .5f*(frame[0]+frame[1]);
    return frame[inputChannel(source,side)];
}

struct Media {
    std::string id;
    int sampleRate = 48000;
    int channels = 2;
    std::vector<float> interleaved;
};
using MediaPtr = std::shared_ptr<const Media>;

struct Note {
    double startQ = 0;
    double lengthQ = 1;
    int pitch = 60;
    float velocity = 0.8f;
    double hiddenHeadQ=0,hiddenLengthQ=0; // Restore cropped MIDI when revealing the left edge.
};

struct AutoPoint {
    double quarter = 0;
    float value = 0;
    float curve = 0; // Bend of the segment from here to the next point.
};
struct Lane {
    std::string id;
    std::vector<AutoPoint> points;
    bool enabled=true;
};

// A monotonic rational curve with exact endpoints. Positive bends rise later.
inline float automationShape(float t,float curve) {
    if (curve==0) return t;
    const float k=curve>0?1+7*curve:1/(1-7*curve);
    return t/(t+k*(1-t));
}

// The two linked edges also remember the user's unlinked fade settings.
struct FadeLink {
    std::string peer;
    double restoreQ=0;
    bool restorePower=false;
};

struct VocalNote {
    int first=0,end=0;
    float center=0,cents=0,steady=0,blendMs=0;
    std::vector<float> line;
    std::shared_ptr<const std::vector<float>> pcm;
};
struct VocalLayer { std::vector<VocalNote> notes; };

struct Clip {
    std::string id;
    std::string name;
    double startQ = 0;
    double lengthQ = 4;
    double offsetQ = 0;
    std::string mediaId;
    std::vector<Note> notes;
    uint32_t color = 0xFFB49637;
    double fadeInQ = 0;
    double fadeOutQ = 0;
    bool powerIn = false;
    bool powerOut = false;
    std::vector<Lane> automation;
    FadeLink linkIn,linkOut;
    // Multiple simultaneous takes share stereo media. The channel choice
    // belongs to each clip independently of subsequent track input changes.
    InputSource recordedSource=InputSource::Stereo;
    // Only arrangement slices carry a source reference. The immutable
    // performance in Track::takes keeps its own ID and is never mixed in.
    std::string takeId;
    std::string passId; // Same recording and loop iteration across armed tracks.
    std::shared_ptr<const VocalLayer> vocal;
    bool vocalBypass=false;
    bool disabled=false;
    // Paired edges use opposite bends, keeping equal power at every sample.
    float bendIn=0,bendOut=0;
    void normalizeFades();
    // Notes remain in source time, even when the right edge hides them.
    double visibleLength(const Note& note) const {
        if (!(note.startQ>=0 && note.startQ<lengthQ && note.lengthQ>0)) return 0;
        const double remaining=lengthQ-note.startQ;
        return note.lengthQ<remaining?note.lengthQ:remaining;
    }
};

// The caller selects two clips on one track. Either time order is accepted.
bool crossfadeClips(Clip& a, Clip& b);

struct DeviceState {
    std::string id;
    std::string type;
    std::string name;
    bool bypass = false;
    float inputTrim = 0, outputTrim = 0;
    std::string pluginPath;
    std::string state;
    std::map<std::string, float> params;
};

struct SendState {
    std::string target;
    float levelDb = -100.f;
    bool pre = false;
};

struct Track {
    std::string id;
    std::string name;
    TrackType type = TrackType::Audio;
    std::string output;
    float volumeDb = 0.f;
    float pan = 0.f;
    bool mute = false;
    bool solo = false;
    bool arm = false;
    uint32_t color = 0xFF3C3732;
    std::vector<DeviceState> devices;
    std::vector<Clip> clips;
    std::vector<std::optional<Clip>> slots;
    std::vector<SendState> sends;
    InputSource inputSource=InputSource::Stereo;
    Monitoring monitoring=Monitoring::Auto;
    double offsetMs=0; // Playback only. Positive values play later.
    std::vector<Clip> takes;
    // This controls capture, independently of whether the stack is expanded.
    bool takeLanesEnabled=false;
    int midiChannel=0; // 0 receives all channels, 1..16 select an external MIDI input channel.
    bool folded=false;
    std::string editLink; // Editing membership is independent of bus routing.
    std::string pluginSource; // MIDI instrument device ID, never an OS audio input.
    int pluginBus = 0; // Zero-based VST3 audio bus.
    double boundedOffsetMs() const;
    double playbackOffsetQ(double bpm) const {return boundedOffsetMs()*bpm/60000.;}
    bool linkCrossfade(Clip& a,Clip& b);
    void unlinkFade(Clip& clip,bool incoming);
    // A before-image enables creation only for newly introduced overlaps.
    void syncCrossfades(const Track* before=nullptr);
};

struct Marker {
    std::string name;
    double quarter = 0;
    uint32_t color = 0xFFDAA520;
};

struct MidiBinding {
    int channel = 0; // zero-based
    int cc = 0;
    std::string id; // canonical automation lane ID
    bool operator==(const MidiBinding&) const = default;
};

struct Project {
    int format = 1;
    std::string name = "Untitled";
    double bpm = 120;
    int numerator = 4;
    int denominator = 4;
    bool loop = true;
    // View metadata. A zero base uses automatic sizing until a divider is moved.
    float arrangeHeight=0;
    std::map<std::string,float> laneWeights;
    bool fixedLoop = false;
    bool punchIn=false,punchOut=false;
    double loopStart = 0;
    double loopEnd = 16;
    double playhead = 0;
    bool metronome = true;
    float metronomeLevel = 0.35f;
    std::vector<std::string> scenes;
    std::vector<Marker> markers;
    float macros[8] {};
    Track master;
    std::vector<Track> tracks;
    std::vector<Lane> automation;
    std::vector<MidiBinding> midiBindings;
    std::map<std::string, MediaPtr> media;
    std::string samplerDirectory; // Resolved only for a project-local factory bank.

    void setTempo(double newBpm);
    bool bindMidi(int channel, int cc, const std::string& id);
    bool unbindMidi(const std::string& id);
    Track* findTrack(const std::string& id);
    const Track* findTrack(const std::string& id) const;
    bool canRoute(const Track& source, const std::string& destination, bool wrap=false) const;
    DeviceState* findDevice(const std::string& id);
    const DeviceState* findDevice(const std::string& id) const;
    std::string newId(const char* prefix);

    bool saveToFolder(const std::string& folder) const;
    bool loadFromFolder(const std::string& folder,bool previous=false,const std::string& alternateAudio={},
                        std::vector<std::string>* missing=nullptr);

    static Project makeEmpty();
    static Project makeShowcase();
};

const char* trackTypeName(TrackType t);
TrackType trackTypeFromName(const std::string& s);

} // namespace ghovlz
