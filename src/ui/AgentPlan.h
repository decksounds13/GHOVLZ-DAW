#pragma once

#include "model/Project.h"
#include <string>
#include <vector>

namespace ghovlz {

// A preview only. The application assigns fresh device IDs upon insertion.
struct AgentPlan {
    std::string name;
    std::vector<DeviceState> devices;
    std::vector<std::string> details;
    std::vector<std::vector<std::string>> edits;
    // New positions -> original zero-based indices. Empty keeps rack order.
    std::vector<int> order;
};

std::string agentRequest(const std::string& prompt,bool synth,const std::string& model);
bool parseAgentResponse(const std::string& body,bool synth,AgentPlan& plan,std::string& error);

} // namespace ghovlz
