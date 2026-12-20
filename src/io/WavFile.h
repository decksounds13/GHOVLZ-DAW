#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace ghovlz {

struct WavData {
    int sampleRate = 48000;
    int channels = 2;
    std::vector<float> interleaved;
};

bool writeWav24(const std::string& path, const float* interleaved, int channels, int frames, int sampleRate);
bool writeWav24(std::ostream& stream, const float* interleaved, int channels, int frames, int sampleRate);
bool readWav(const std::string& path, WavData& out);
// Read just the header (0), a bounded audition, or the full file (-1).
bool readWavPrefix(const std::string& path,WavData& out,int seconds,int& sourceFrames);
bool matchesWav24(const std::string& path, const float* data, int channels, int frames, int rate);

} // namespace ghovlz
