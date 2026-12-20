#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace ghovlz {
// The key dialog is modal. Only invoke it on the desktop UI thread.
bool configureAgentKey(void* hwnd,std::string& message);
bool forgetAgentKey(std::string& message);
std::string agentKeySource();
// Capacity includes the terminator. The caller owns and clears its buffer.
bool copyAgentKey(wchar_t* dest,std::size_t capacity);

namespace agentKeyDetail {
// Shared by the three key sources and the credential-free validation tests.
bool copyToken(std::wstring_view token,wchar_t* dest,std::size_t capacity);
}
} // namespace ghovlz
