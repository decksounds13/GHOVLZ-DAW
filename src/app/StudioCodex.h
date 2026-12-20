#pragma once

#include <string>
#include <string_view>

namespace ghovlz {
// Private build only. Use the executable pinned by this build, on a worker.
bool studioSignedIn(const std::wstring& cliPath);
bool requestCodexPlan(const std::wstring& cliPath,const std::string& requestBody,
                      std::string& responseBody,std::string& error);

// Pure adapters shared with offline tests. A successful envelope still has
// to pass the DAW's corresponding sound, MIDI or edit plan validator.
namespace studioCodex {
struct Proposal {
    std::string name,schema,prompt;
};
bool chatGptStatus(std::string_view status);
bool prepare(const std::string& requestBody,Proposal& proposal);
bool wrap(const Proposal& proposal,const std::string& answer,std::string& responseBody);
}
} // namespace ghovlz
