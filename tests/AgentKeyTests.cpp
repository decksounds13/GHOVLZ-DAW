#include "app/AgentKeys.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>

using namespace ghovlz;
namespace {
using agentKeyDetail::copyToken;
bool allZero(const auto& buffer) {
    return std::all_of(buffer.begin(),buffer.end(),[](auto c){return c==0;});
}
}

// Deliberately exercise synthetic inputs only. Unit tests must never consult
// the real credential manager, environment token or system clipboard.
TEST_CASE("Bearer token validation bounds, terminates and wipes the supplied buffer","[agentkeys31]") {
    std::array<wchar_t,1025> output;
    output.fill(L'X');
    constexpr std::wstring_view sample=L"Synthetic_01-.~+/=";
    REQUIRE(copyToken(sample,output.data(),output.size()));
    CHECK(std::wstring_view(output.data())==sample);
    CHECK(std::all_of(output.begin()+sample.size(),output.end(),[](auto c){return c==0;}));
    REQUIRE(copyToken(std::wstring_view(output.data(),sample.size()),output.data(),output.size()));
    CHECK(std::wstring_view(output.data())==sample);
    CHECK_FALSE(copyToken(sample,nullptr,output.size()));
    CHECK_FALSE(copyToken(sample,output.data(),0));
    CHECK_FALSE(copyToken(sample,output.data(),sample.size()));
    CHECK(allZero(output));
    const std::wstring max(1024,L'q');
    REQUIRE(copyToken(max,output.data(),output.size()));
    CHECK(output[1023]==L'q');
    CHECK(output[1024]==0);
    CHECK_FALSE(copyToken(max+L"z",output.data(),output.size()));
    CHECK(allZero(output));
}

TEST_CASE("Invalid token characters cannot enter the authorization header","[agentkeys31]") {
    std::array<wchar_t,80> output;
    for(const auto* invalid:{L"",L" extra",L"trailing ",L"Bearer synthetic",L"quoted\"",L"nonascii\u2026",
                             L"synthetic\r\nOther-Header",L"with\tspace",L"part:part",L"line\nbreak"}) {
        output.fill(L'X');
        CHECK_FALSE(copyToken(invalid,output.data(),output.size()));
        CHECK(allZero(output));
    }
    output.fill(L'X');
    CHECK_FALSE(copyToken(std::wstring_view(L"bad\0suffix",10),output.data(),output.size()));
    CHECK(allZero(output));
    CHECK_FALSE(copyAgentKey(nullptr,0));
}

#ifndef _WIN32
TEST_CASE("Unsupported platforms never return a usable Windows credential","[agentkeys31]") {
    std::array<wchar_t,8> output;
    output.fill(L'X');
    CHECK_FALSE(copyAgentKey(output.data(),output.size()));
    CHECK(allZero(output));
    CHECK(agentKeySource().empty());
}
#endif
