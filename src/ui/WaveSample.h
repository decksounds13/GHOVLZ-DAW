#pragma once
#include "dsp/WaveData.h"
#include <memory>

namespace ghovlz {
struct Media;
enum class SliceMode { Pitch,Fixed,Sliding,Single };
enum class SliceOp {
    None,Open,Close,Source,Listen,Commit,Fit,Selection,Start,End,Window,Count,Scan,
    Whole,Zoom,ResetZoom,Normalize,Align,Seam,Pitch,Fixed,Sliding,Single
};

// One staging area per editor. A selection is a half-open interval of source
// samples. Only the explicit Apply action publishes its table to the synth.
struct WaveSample {
    std::vector<float> source;
    int rate=0,first=0,last=0,viewStart=0,viewEnd=0;
    int window=2048,count=32,cursor=0;
    bool align=false,normalize=false,seam=false,dirty=false;
    SliceMode mode=SliceMode::Sliding;
    std::string path,name,error;
    WaveTable candidate;
    std::vector<int> starts;
    SliceOp dragging=SliceOp::None,playing=SliceOp::None;
    int anchor=0,initial=0;
    struct Bin {float lo,hi,rms;};
    std::vector<Bin> bins;
    int cachedFrom=-1,cachedTo=-1;
    bool load(const std::filesystem::path&);
    bool rebuild();
    void trim(int begin,int end);
    void fit(bool selection);
    void zoom(int direction);
    void histogram(int columns);
    int limit() const;
    std::shared_ptr<Media> preview(bool table,int sampleRate) const;
};
} // namespace ghovlz
