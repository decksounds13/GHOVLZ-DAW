#include "app/AgentClient.h"
#include "app/AgentKeys.h"
#ifdef GHOVLZ_STUDIO_CODEX
#include "app/StudioCodex.h"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#ifdef GHOVLZ_STUDIO_CODEX
#include <appmodel.h>
#include <filesystem>
#include <vector>
#endif
#endif

namespace ghovlz {
namespace {
#ifdef GHOVLZ_STUDIO_CODEX
// Store updates change the versioned WindowsApps directory. Resolve only
// this package family, never a binary on PATH or in the project folder.
std::wstring studioCli() {
    constexpr auto family=L"OpenAI.Codex_2p2nqsd0c76g0";
    UINT32 count=0,size=0;
    if(GetPackagesByPackageFamily(family,&count,nullptr,&size,nullptr)==ERROR_INSUFFICIENT_BUFFER &&
       count && count<=64 && size && size<=65536) {
        std::vector<wchar_t*> names(count);
        std::vector<wchar_t> storage(size);
        if(!GetPackagesByPackageFamily(family,&count,names.data(),&size,storage.data())) {
            for(UINT32 i=0;i<count;++i) {
                UINT32 len=0;
                if(GetPackagePathByFullName(names[i],&len,nullptr)!=ERROR_INSUFFICIENT_BUFFER ||
                   !len || len>32768) continue;
                std::vector<wchar_t> path(len);
                if(GetPackagePathByFullName(names[i],&len,path.data())) continue;
                const auto exe=std::filesystem::path(path.data())/L"app"/L"resources"/L"codex.exe";
                std::error_code ec;
                if(std::filesystem::is_regular_file(exe,ec)) return exe.wstring();
            }
        }
    }
    return GHOVLZ_STUDIO_CODEX;
}
#endif
constexpr std::string_view defaultModel="gpt-5-mini";
constexpr size_t maxModel=96;
bool asciiWord(unsigned c) {
    return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9');
}

#ifdef _WIN32
constexpr size_t maxBytes=1024*1024;

struct HttpHandle {
    HINTERNET value;
    explicit HttpHandle(HINTERNET h):value(h) {}
    HttpHandle(const HttpHandle&)=delete;
    HttpHandle& operator=(const HttpHandle&)=delete;
    ~HttpHandle(){if(value) WinHttpCloseHandle(value);}
};

// Read straight into the header buffer. Avoid a second API key in a string,
// a persisted configuration object, a diagnostic or any user-visible text.
struct BearerHeader {
    static constexpr std::wstring_view prefix=L"Authorization: Bearer ";
    std::array<wchar_t,prefix.size()+1025> text{};
    DWORD length=0;
    BearerHeader() {
        auto* key=text.data()+prefix.size();
        if (!copyAgentKey(key,1025)) return;
        const auto n=DWORD(std::char_traits<wchar_t>::length(key));
        std::copy(prefix.begin(),prefix.end(),text.begin());
        length=DWORD(prefix.size())+n;
    }
    BearerHeader(const BearerHeader&)=delete;
    BearerHeader& operator=(const BearerHeader&)=delete;
    void clear(){SecureZeroMemory(text.data(),sizeof(text));length=0;}
    ~BearerHeader(){clear();}
};

const char* httpError(DWORD status) {
    if (status>=300 && status<400) return "OpenAI returned a redirect. The request was stopped.";
    switch (status) {
        case 400: return "OpenAI rejected the request. Check the model and tool settings.";
        case 401: return "OpenAI rejected the API key. Replace it in Assistant.";
        case 403: return "This account cannot use the requested OpenAI model.";
        case 404: return "OpenAI could not find the requested model.";
        case 408: case 504: return "The OpenAI request timed out.";
        case 413: return "The request is too large. Try a shorter prompt.";
        case 429: return "OpenAI rate or quota limit reached. Check usage or try again later.";
        default: return status>=500?"OpenAI is temporarily unavailable.":"OpenAI rejected the request.";
    }
}

const char* connectionError() {
    switch (GetLastError()) {
        case ERROR_WINHTTP_TIMEOUT: return "The OpenAI request timed out.";
        case ERROR_WINHTTP_SECURE_FAILURE: return "Could not verify the secure OpenAI connection.";
        default: return "Could not complete the OpenAI request. Check your network connection.";
    }
}
#endif
} // namespace

std::string agentModel() {
#ifdef _WIN32
    char buffer[maxModel+1]{};
    const auto n=GetEnvironmentVariableA("GHOVLZ_OPENAI_MODEL",buffer,DWORD(sizeof(buffer)));
    const std::string_view id(buffer,n<=maxModel?n:0);
#else
    const auto* model=std::getenv("GHOVLZ_OPENAI_MODEL");
    const std::string_view id=model?model:"";
#endif
    if (id.empty() || id.size()>maxModel || !asciiWord(id.front())) return std::string(defaultModel);
    for (const auto c:id)
        if (!asciiWord(c) && c!='.' && c!='-' && c!='_' && c!=':') return std::string(defaultModel);
    return std::string(id);
}

bool agentStudio() {
#ifdef GHOVLZ_STUDIO_CODEX
    return true;
#else
    return false;
#endif
}
bool checkStudioSignIn() {
#ifdef GHOVLZ_STUDIO_CODEX
    return studioSignedIn(studioCli());
#else
    return false;
#endif
}
bool agentConfigured() {
#ifdef GHOVLZ_STUDIO_CODEX
    // Authentication is verified in the worker before each request.
    return true;
#elif defined(_WIN32)
    return BearerHeader{}.length!=0;
#else
    return false;
#endif
}

bool requestAgentPlan(const std::string& requestBody,std::string& responseBody,std::string& error) {
    responseBody.clear();
    error.clear();
#ifdef GHOVLZ_STUDIO_CODEX
    return requestCodexPlan(studioCli(),requestBody,responseBody,error);
#elif !defined(_WIN32)
    (void)requestBody;
    error="Online agent plans are available on Windows only.";
    return false;
#else
    auto fail=[&](const char* message){error=message;return false;};
    if (requestBody.empty() || requestBody.size()>maxBytes) return fail("Invalid or oversized agent request.");
    BearerHeader auth;
    if (!auth.length) return fail("Add your OpenAI key in Assistant.");
    using Clock=std::chrono::steady_clock;
    const auto deadline=Clock::now()+std::chrono::seconds(90);
    HttpHandle session(WinHttpOpen(L"GHOVLZ DAW",WINHTTP_ACCESS_TYPE_NO_PROXY,
                                   WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    if (!session.value || !WinHttpSetTimeouts(session.value,5000,8000,15000,45000))
        return fail(connectionError());
    HttpHandle host(WinHttpConnect(session.value,L"api.openai.com",INTERNET_DEFAULT_HTTPS_PORT,0));
    if (!host.value) return fail(connectionError());
    HttpHandle request(WinHttpOpenRequest(host.value,L"POST",L"/v1/responses",nullptr,
        WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));
    if (!request.value) return fail(connectionError());
    auto option=[&](DWORD id,DWORD value){return WinHttpSetOption(request.value,id,&value,sizeof(value));};
    if (!option(WINHTTP_OPTION_REDIRECT_POLICY,WINHTTP_OPTION_REDIRECT_POLICY_NEVER) ||
        !option(WINHTTP_OPTION_DISABLE_FEATURE,WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION) ||
        !option(WINHTTP_OPTION_MAX_RESPONSE_HEADER_SIZE,64*1024))
        return fail("Could not initialise the secure OpenAI request.");
    if (!WinHttpAddRequestHeaders(request.value,auth.text.data(),auth.length,WINHTTP_ADDREQ_FLAG_ADD))
        return fail("Could not authorise the OpenAI request.");
    auth.clear();
    const DWORD size=DWORD(requestBody.size());
    if (!WinHttpSendRequest(request.value,L"Content-Type: application/json\r\nAccept: application/json\r\n",
            DWORD(-1),const_cast<char*>(requestBody.data()),size,size,0) ||
        !WinHttpReceiveResponse(request.value,nullptr))
        return fail(connectionError());
    DWORD status=0,length=sizeof(status);
    if (!WinHttpQueryHeaders(request.value,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,&status,&length,WINHTTP_NO_HEADER_INDEX))
        return fail(connectionError());
    if (status!=200) return fail(httpError(status));
    std::string body;
    char chunk[8192];
    for (;;) {
        const auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now()).count();
        if (remaining<=0) return fail("The OpenAI request timed out.");
        if (!option(WINHTTP_OPTION_RECEIVE_TIMEOUT,DWORD(std::min<long long>(remaining,15000))))
            return fail(connectionError());
        DWORD n=0;
        if (!WinHttpReadData(request.value,chunk,sizeof(chunk),&n)) return fail(connectionError());
        if (!n) break;
        if (body.size()+n>maxBytes) return fail("OpenAI returned an oversized response.");
        body.append(chunk,n);
    }
    if (body.empty()) return fail("OpenAI returned an empty response.");
    responseBody.swap(body);
    return true;
#endif
}
} // namespace ghovlz
