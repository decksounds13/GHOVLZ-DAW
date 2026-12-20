#pragma once
#include "model/Project.h"
#include <stop_token>
namespace ghovlz {
struct MidiPart;
DeviceState fileInstrument(const MidiPart& part);
std::shared_ptr<const Media> previewFile(const std::string& path,bool wave,int rate,double bpm,
                                         std::stop_token cancel,std::string& error);
}
