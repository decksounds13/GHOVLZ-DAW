#pragma once
#include <array>
#include "ui/Spectrum3D.h"
#include <cstdint>
#include <memory>
#include <string>
#include <iosfwd>
#include <vector>

namespace ghovlz {
class Engine;
struct ScopeAnalysis;

// IDs follow ParametricEqProject/Source/ScopeModules.h. Tiled is a window
// that shares the nine ROG modules, never a slot in the single-row strip.
struct ScopeStrip {
    enum Module {Input=0,Spectrogram,Spectrum,Phase,Waveform,Stereo,Loudness,Output,History,Waterfall,Harmonics,Tiled};
    static constexpr const char* names[]={"Input","Spectrogram","Spectrum","Goniometer","Oscilloscope",
        "Stereogram","Loudness","Output","History","3D spectrogram","Harmonics","ROG tiled"};
    static constexpr const char* layouts[]={"Mix","Compact","Detail","ROG"};
    enum Option {Fft,Range,Peak,Rms,Hold,Target,Duration,Wave,Palette,Fill,Ridge,HistorySpan,Thd,Speed,Style,Depth,Height,Lighting,Reverse,Closed,Smooth,Span,Exposure,OptionCount};
    struct Choice {const char* label;std::array<const char*,3> values;int initial;};
    static constexpr Choice choices[OptionCount]={
        {"FFT size",{"2048","4096","8192"},1},{"Spectrum floor",{"-60 dB","-84 dB","-108 dB"},1},
        {"Peak mode",{"Sample","True peak",nullptr},0},{"RMS window",{"100 ms","300 ms","1 s"},1},
        {"Peak hold",{"1 s","3 s","Until reset"},2},{"LUFS target",{"-23","-14","-9"},1},
        {"Heat map",{"3.75 s","7.5 s","15 s"},1},{"Wave span",{"5 ms","15 ms","30 ms"},1},
        {"Colors",{"Studio","ROG",nullptr},0},{"FFT fill",{"Off","On",nullptr},1},
        {"Peak trace",{"Off","Decay","Hold"},1},{"History",{"10 s","20 s","30 s"},2},
        {"Harmonics",{"H2 to H8","Residual",nullptr},0},{"Peak decay",{"Fast","Medium","Slow"},1},
        {"Display",{"Surface","Contours","Wire"},0},{"Time depth",{"Short","Square","Long"},1},
        {"Peak height",{"Low","Normal","High"},1},{"Lighting",{"Soft","Studio","Contrast"},1},
        {"Frequency",{"Low front","High front",nullptr},0},{"Sides",{"Open","Closed",nullptr},1},
        {"Smoothing",{"Raw","Light","Soft"},1},{"Time rows",{"64","128","192"},1},
        {"Brightness",{"Dim","Normal","Bright"},1}};
    using Values=std::array<int,OptionCount>;
    static constexpr Values initialValues() {
        Values a{};for(int i=0;i<OptionCount;++i) a[i]=choices[i].initial;return a;
    }
    Values values=initialValues();
    static constexpr std::array<float,8> defaultSplits{1.f/3,1.f/3,.5f,1.f/3,.5f,.5f,.5f,.5f};
    std::array<float,8> splits=defaultSplits;
    using Layout=std::vector<int>;
    inline static const Layout defaults{Input,Spectrogram,Spectrum,Phase,Loudness,Output};
    Layout order=defaults;
    std::vector<float> widths{.115f,.216f,.252f,.14f,.162f,.115f};
    bool visible=false,follow=false,pre=false,frozen=false,settings=false;
    static constexpr int defaultHeight=90;
    int height=defaultHeight,focus=-1,preset=0;
    Spectrum3D::Camera camera;
    bool settings3D=false;
    // Window requests are consumed on the platform thread. Fullscreen is
    // transient and restores the previous host, including a floated window.
    struct Host {
        bool open=false,full=false,returnToDock=false;
        void expand() {if(!full) {returnToDock=!open;open=full=true;}}
        void restore() {if(full) {full=false;open=!returnToDock;}else open=false;returnToDock=false;}
    };
    std::array<Host,Tiled+1> hosts{};
    uint32_t source=0;
    std::shared_ptr<ScopeAnalysis> analysis;
    bool enabled(int module) const;
    void choose(int layout);
    void enable(int module);
    void resizePair(int index,float fraction);
    float extent(float h) const;
    void update(Engine&,const std::string& id);
    void clear(Engine&);
    void write(std::ostream&) const;
    bool read(std::istream&,int version=7);
};
}
