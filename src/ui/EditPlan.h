#pragma once
#include "ui/AgentPlan.h"

namespace ghovlz {
// Base is a snapshot in signal order. No project identity leaves this module.
// A proposal is indexed by the original slots, even when it requests a move.
bool canAgentEdit(const std::string& type);
std::string editRequest(const std::string& prompt,const std::vector<DeviceState>& base,const std::string& model);
bool parseEditResponse(const std::string& body,const std::vector<DeviceState>& base,AgentPlan& plan,std::string& error);
AgentPlan editExample(const std::vector<DeviceState>& base);
} // namespace ghovlz
