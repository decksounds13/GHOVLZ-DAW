#pragma once
#include "model/Project.h"
#include <string_view>

namespace ghovlz {
inline constexpr std::string_view samplerMediaPrefix="GHOVLZ-SAMPLE:";
struct NamFiles {
    std::string version,model,ir;
    bool read(const std::string& state);
    std::string replace(const std::string& amp,const std::string& cab) const;
private:
    std::string prefix,tail,controller;
};
struct PortableResult {
    bool ok=false;
    std::string folder,message;
};
PortableResult savePortable(Project snapshot,const std::string& parent,
                            const std::string& original,const std::string& chart);
std::string storedDeviceState(const DeviceState&,const std::string& folder);
bool resolvePortable(Project&,const std::string& folder,bool banks,std::vector<std::string>* missing);
}
