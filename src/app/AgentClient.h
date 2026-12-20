#pragma once

#include <string>

namespace ghovlz {
bool agentConfigured();
bool agentStudio();
bool checkStudioSignIn();
std::string agentModel();
// Synchronous, for the agent worker only. Errors never include server content.
bool requestAgentPlan(const std::string& requestBody,std::string& responseBody,std::string& error);
} // namespace ghovlz
