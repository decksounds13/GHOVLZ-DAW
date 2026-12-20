#pragma once
#include "model/Project.h"
#include "core/Types.h"
#include <memory>
#include <filesystem>

namespace ghovlz {
inline bool isLayerRack(const std::string& type) {return type=="effectrack" || type=="instrumentrack";}
struct RackStage {int uid=0;std::string type;std::string tables{};};
struct RackLayer {int uid=0;std::string name;std::vector<RackStage> stages;};
struct RackMapping {int macro=0;std::string target;float low=0,high=1;}; // zero-based, normalized
struct RackLayout {
    std::vector<RackLayer> layers;
    std::vector<RackMapping> mappings;
    int nextUid=1;
};
inline std::string stageKey(int uid,const std::string& key) {return "d"+std::to_string(uid)+"."+key;}
inline std::string layerKey(int uid,const std::string& key) {return "l"+std::to_string(uid)+"."+key;}
inline std::string macroKey(int i) {return "macro"+std::to_string(i+1);}
// Macro 1..8 in [0,1], then layer keys gain (-60..12 dB), pan (-1..1), mute, solo,
// keyLow/keyHigh, velLow/velHigh (0..127 and 1..127), stage keys @bypass, @input, @output, then every parameter.
bool allowedRackStage(const std::string& type,bool instrument);
RackLayout defaultRack(bool instrument);
std::string encodeRack(const RackLayout&);
bool decodeRack(const std::string&,bool instrument,RackLayout&,std::string& error);
bool saveRackFile(const std::filesystem::path&,const DeviceState&,std::string& error);
bool loadRackFile(const std::filesystem::path&,DeviceState&,std::string& error);
const std::vector<DeviceState>& factoryRacks();
std::unique_ptr<Device> makeLayerRack(const std::string& type,const RackLayout&,const std::string& samplerDirectory={});
void setRackTempo(Device&,double);
float rackLayerPeak(const Device&,int layer,int channel);
}
