#pragma once

#include "core/Types.h"

#include <memory>
#include <string>
#include <vector>

namespace ghovlz {

std::unique_ptr<Device> createDevice(const std::string& type);
std::unique_ptr<Device> projectSampler(const std::string& directory);
const std::vector<float>* customSamplerAudio(const Device&);
std::vector<std::string> nativeDeviceTypes();
std::string deviceDisplayName(const std::string& type);

// EQ response for the UI thread. Returns dB, one value per frequency.
std::vector<float> eqMagnitudeDb(const Device& eq, double sampleRate, const std::vector<float>& freqs);

void setEffectBpm(Device& device,double bpm);

// Lock-free readings published once per callback by the native effects.
float shapeReading(const Device& device,int index);
float stereoReading(const Device& device,int index);
float effectReading(const Device& device,int index);

// Current per-channel nonlinear profile for the Analog graph (pre-mix).
float analogCurve(const Device& device,int band,int channel,float input);

// Linear strike envelope for the drum machine's eight mapped pads.
float drumPadLevel(const Device& device,int pad);

AnalyzerSnapshot readAnalyzer(const Device& device);

} // namespace ghovlz
