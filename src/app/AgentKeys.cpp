#include "app/AgentKeys.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <cwchar>
#include <mutex>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincred.h>
#endif

namespace ghovlz {
namespace {
constexpr std::size_t maxKey=1024;

void erase(wchar_t* dest,std::size_t count) {
    if(!dest || !count) return;
#ifdef _WIN32
    SecureZeroMemory(dest,count*sizeof(wchar_t));
#else
    volatile wchar_t* p=dest;
    while(count--) *p++=0;
#endif
}

// Same token alphabet as the WinHTTP Bearer header. Reject truncation,
// embedded NULs, whitespace and non-ASCII rather than altering the key.
bool valid(std::wstring_view token) {
    return !token.empty() && token.size()<=maxKey &&
        std::all_of(token.begin(),token.end(),[](wchar_t c) {
            return (c>=L'0' && c<=L'9') || (c>=L'a' && c<=L'z') || (c>=L'A' && c<=L'Z') ||
                   std::wstring_view(L"-._~+/=").find(c)!=std::wstring_view::npos;
        });
}
} // namespace

bool agentKeyDetail::copyToken(std::wstring_view token,wchar_t* dest,std::size_t capacity) {
    if(!dest || !capacity) return false;
    if(token.size()>=capacity || !valid(token)) {
        erase(dest,capacity);
        return false;
    }
    if(dest!=token.data()) std::wmemmove(dest,token.data(),token.size());
    erase(dest+token.size(),capacity-token.size());
    return true;
}

#ifdef _WIN32
namespace {
// This exact generic target is the only credential GHOVLZ reads or deletes.
// CRED_PERSIST_LOCAL_MACHINE keeps it in the current Windows user's vault.
wchar_t targetName[]=L"GHOVLZ DAW/OpenAI API Key";

struct Secret {
    std::array<wchar_t,maxKey+1> text{};
    Secret()=default;
    Secret(const Secret&)=delete;
    Secret& operator=(const Secret&)=delete;
    void clear() {erase(text.data(),text.size());}
    ~Secret() {clear();}
};
struct Store {
    std::mutex lock;
    Secret session;
};
Store& store() {
    static Store keys;
    return keys;
}

enum class Source { None, Session, Windows, Environment };
Source readKey(wchar_t* dest,std::size_t capacity) {
    if(!dest || !capacity) return Source::None;
    auto& keys=store();
    std::lock_guard guard(keys.lock);
    if(keys.session.text.front()) {
        return agentKeyDetail::copyToken(keys.session.text.data(),dest,capacity)
            ?Source::Session:Source::None;
    }
    // Copy directly from Windows to the caller. Don't retain a second
    // long-lived copy of a remembered key in the application.
    PCREDENTIALW credential=nullptr;
    if(CredReadW(targetName,CRED_TYPE_GENERIC,0,&credential)) {
        const auto bytes=credential->CredentialBlobSize;
        const auto count=bytes/sizeof(wchar_t);
        bool ok=false;
        if(credential->CredentialBlob && bytes) {
            if(bytes%sizeof(wchar_t)==0 && count<=maxKey && count<capacity) {
                std::memcpy(dest,credential->CredentialBlob,bytes);
                ok=agentKeyDetail::copyToken({dest,count},dest,capacity);
            }
            SecureZeroMemory(credential->CredentialBlob,bytes);
        }
        CredFree(credential);
        if(!ok) erase(dest,capacity);
        return ok?Source::Windows:Source::None;
    }
    const auto limit=std::min(capacity,maxKey+1);
    const auto size=GetEnvironmentVariableW(L"OPENAI_API_KEY",dest,static_cast<DWORD>(limit));
    if(size && size<limit && agentKeyDetail::copyToken({dest,size},dest,capacity))
        return Source::Environment;
    erase(dest,capacity);
    return Source::None;
}

bool useKey(Secret& input,std::size_t count,bool remember) {
    auto& keys=store();
    std::lock_guard guard(keys.lock);
    if(!remember) {
        // A session override leaves a previous saved credential intact.
        return agentKeyDetail::copyToken({input.text.data(),count},keys.session.text.data(),keys.session.text.size());
    }
    wchar_t username[]=L"OpenAI";
    CREDENTIALW credential{};
    credential.Type=CRED_TYPE_GENERIC;
    credential.TargetName=targetName;
    credential.UserName=username;
    credential.Persist=CRED_PERSIST_LOCAL_MACHINE;
    credential.CredentialBlobSize=static_cast<DWORD>(count*sizeof(wchar_t));
    credential.CredentialBlob=reinterpret_cast<LPBYTE>(input.text.data());
    if(!CredWriteW(&credential,0)) return false;
    keys.session.clear();
    return true;
}

// A zero-control Win32 dialog template provides a native modal loop, DPI-
// scaled dialog units and keyboard navigation without an external resource.
struct alignas(DWORD) KeyDialog {
    DLGTEMPLATE window{WS_POPUP|DS_CENTER|DS_SETFONT,0,0,0,0,294,166};
    WORD menu=0,dialogClass=0,caption=0,pointSize=9;
    wchar_t face[9]=L"Segoe UI";
};
static_assert(offsetof(KeyDialog,menu)==sizeof(DLGTEMPLATE));

enum { KeyEdit=101,PasteButton,RememberBox,Hint,Brand };
constexpr wchar_t defaultHint[]=L"Off uses this key until you exit GHOVLZ. On saves it in Windows Credential Manager for your Windows account.";

bool addControls(HWND window) {
    SetWindowTextW(window,L"GHOVLZ DAW - OpenAI API key");
    const auto font=SendMessageW(window,WM_GETFONT,0,0);
    auto add=[&](const wchar_t* cls,const wchar_t* text,int id,DWORD style,int x,int y,int w,int h) {
        if(id!=Brand)y+=20;
        RECT r{x,y,x+w,y+h};
        MapDialogRect(window,&r);
        HWND ctl=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,
            r.left,r.top,r.right-r.left,r.bottom-r.top,window,reinterpret_cast<HMENU>(INT_PTR(id)),
            GetModuleHandleW(nullptr),nullptr);
        if(ctl) SendMessageW(ctl,WM_SETFONT,WPARAM(font),FALSE);
        return ctl!=nullptr;
    };
    if(!add(L"STATIC",L"GHOVLZ     /     Assistant",Brand,SS_LEFT,12,9,270,13) ||
       !add(L"STATIC",L"Enter your OpenAI API &key for Assistant prompts.",-1,SS_LEFT,12,10,270,14) ||
       !add(L"EDIT",L"",KeyEdit,WS_TABSTOP|ES_PASSWORD|ES_AUTOHSCROLL,14,32,203,11) ||
       !add(L"BUTTON",L"&Paste",PasteButton,WS_TABSTOP|BS_OWNERDRAW,224,28,58,18) ||
       !add(L"BUTTON",L"&Remember on this PC",RememberBox,WS_TABSTOP|BS_AUTOCHECKBOX,12,53,270,14) ||
       !add(L"STATIC",defaultHint,Hint,SS_LEFT|SS_NOPREFIX,12,73,270,36) ||
       !add(L"BUTTON",L"&Use key",IDOK,WS_TABSTOP|BS_OWNERDRAW,158,116,60,19) ||
       !add(L"BUTTON",L"Cancel",IDCANCEL,WS_TABSTOP|BS_OWNERDRAW,222,116,60,19)) return false;
    RECT bounds{};
    GetClientRect(window,&bounds);
    const int corner=std::max(12,int(bounds.right/24));
    HRGN region=CreateRoundRectRgn(0,0,bounds.right+1,bounds.bottom+1,corner,corner);
    if(region && !SetWindowRgn(window,region,FALSE))DeleteObject(region);
    SendDlgItemMessageW(window,KeyEdit,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(7,7));
    // Permit one extra character so oversize paste cannot silently submit
    // the first 1024 characters as a different credential.
    SendDlgItemMessageW(window,KeyEdit,EM_SETLIMITTEXT,maxKey+1,0);
    CheckDlgButton(window,RememberBox,BST_UNCHECKED);
    SendMessageW(window,DM_SETDEFID,IDOK,0);
    SetFocus(GetDlgItem(window,KeyEdit));
    return true;
}

void closeDialog(HWND window,INT_PTR result) {
    SetDlgItemTextW(window,KeyEdit,L"");
    SendDlgItemMessageW(window,KeyEdit,EM_EMPTYUNDOBUFFER,0,0);
    EndDialog(window,result);
}
INT_PTR CALLBACK keyDialogProc(HWND window,UINT message,WPARAM w,LPARAM l) {
    // Keep the native masked edit and keyboard navigation. Only the chrome
    // is painted here. The button painter never queries the password field.
    constexpr COLORREF paper=RGB(242,244,248),ink=RGB(17,19,25),panel=RGB(30,33,40),accent=RGB(255,181,90);
    if(message==WM_ERASEBKGND) {
        const auto dc=reinterpret_cast<HDC>(w);
        RECT r{};
        GetClientRect(window,&r);
        const auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc,panel);
        FillRect(dc,&r,brush);
        // Give the empty masked field the same recessed well as the DAW.
        RECT field{12,48,220,66};
        MapDialogRect(window,&field);
        const auto saved=SaveDC(dc);
        SelectObject(dc,brush);
        SelectObject(dc,GetStockObject(DC_PEN));
        SetDCBrushColor(dc,ink);
        SetDCPenColor(dc,RGB(89,96,112));
        RoundRect(dc,field.left,field.top,field.right,field.bottom,9,9);
        RestoreDC(dc,saved);
        return TRUE;
    }
    if(message==WM_CTLCOLORDLG || message==WM_CTLCOLORSTATIC || message==WM_CTLCOLOREDIT || message==WM_CTLCOLORBTN) {
        const auto dc=reinterpret_cast<HDC>(w);
        const auto id=message==WM_CTLCOLORDLG?0:GetDlgCtrlID(reinterpret_cast<HWND>(l));
        const auto bg=id==KeyEdit?ink:panel;
        SetTextColor(dc,id==Brand?accent:id==Hint?RGB(186,194,207):paper);
        SetBkColor(dc,bg);
        SetDCBrushColor(dc,bg);
        return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
    }
    if(message==WM_DRAWITEM) {
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if(item.CtlType!=ODT_BUTTON || (item.CtlID!=IDOK && item.CtlID!=IDCANCEL && item.CtlID!=PasteButton))return FALSE;
        auto dc=item.hDC;
        const int saved=SaveDC(dc);
        auto r=item.rcItem;
        const bool primary=item.CtlID==IDOK,down=item.itemState&ODS_SELECTED;
        SetDCBrushColor(dc,panel);
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SelectObject(dc,GetStockObject(DC_BRUSH));
        SelectObject(dc,GetStockObject(NULL_PEN));
        SetDCBrushColor(dc,primary?(down?RGB(228,141,62):accent):down?RGB(44,47,57):RGB(58,62,73));
        const int rounding=std::max(8,int(r.bottom/3));
        RoundRect(dc,0,0,r.right,r.bottom,rounding,rounding);
        SetTextColor(dc,primary?ink:paper);
        SetBkMode(dc,TRANSPARENT);
        wchar_t label[32]{};
        GetWindowTextW(item.hwndItem,label,32);
        DrawTextW(dc,label,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        if(item.itemState&ODS_FOCUS){InflateRect(&r,-3,-3);DrawFocusRect(dc,&r);}
        RestoreDC(dc,saved);
        return TRUE;
    }
    if(message==WM_INITDIALOG) {
        if(!addControls(window)) closeDialog(window,-1);
        return FALSE;
    }
    if(message==WM_CLOSE || (message==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        closeDialog(window,IDCANCEL);
        return TRUE;
    }
    if(message!=WM_COMMAND) return FALSE;
    const auto edit=GetDlgItem(window,KeyEdit);
    if(LOWORD(w)==PasteButton) {
        SetFocus(edit);
        SendMessageW(edit,EM_SETSEL,0,-1);
        SendMessageW(edit,WM_PASTE,0,0);
        return TRUE;
    }
    if(LOWORD(w)!=IDOK) return FALSE;
    Secret input;
    const int length=GetWindowTextLengthW(edit);
    if(length<=0 || length>int(maxKey) || GetWindowTextW(edit,input.text.data(),int(input.text.size()))!=length ||
       !valid({input.text.data(),static_cast<std::size_t>(length)})) {
        SetDlgItemTextW(window,Hint,L"Enter only the key, without spaces, quotes or a Bearer prefix. Maximum length is 1024 characters.");
        SetFocus(edit);
        SendMessageW(edit,EM_SETSEL,0,-1);
        return TRUE;
    }
    const bool remember=IsDlgButtonChecked(window,RememberBox)==BST_CHECKED;
    if(!useKey(input,static_cast<std::size_t>(length),remember)) {
        SetDlgItemTextW(window,Hint,L"Windows could not save this key. Uncheck Remember to use it for this session.");
        return TRUE;
    }
    closeDialog(window,remember?IDYES:IDOK);
    return TRUE;
}
} // namespace

bool configureAgentKey(void* hwnd,std::string& message) {
    message.clear();
    const KeyDialog dialog;
    const auto result=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&dialog.window,
        static_cast<HWND>(hwnd),keyDialogProc,0);
    if(result==IDYES) message="OpenAI API key saved in Windows Credential Manager.";
    else if(result==IDOK) message="OpenAI API key set for this session.";
    else if(result!=IDCANCEL) message="Could not open the API key dialog.";
    return result==IDYES || result==IDOK;
}

bool forgetAgentKey(std::string& message) {
    auto& keys=store();
    std::lock_guard guard(keys.lock);
    keys.session.clear();
    if(!CredDeleteW(targetName,CRED_TYPE_GENERIC,0) && GetLastError()!=ERROR_NOT_FOUND) {
        message="Session key cleared. Windows could not remove the saved GHOVLZ key.";
        return false;
    }
    message="GHOVLZ keys cleared. OPENAI_API_KEY is unchanged.";
    return true;
}

std::string agentKeySource() {
    Secret scratch;
    switch(readKey(scratch.text.data(),scratch.text.size())) {
        case Source::Session: return "Session";
        case Source::Windows: return "Windows";
        case Source::Environment: return "Environment";
        default: return {};
    }
}

bool copyAgentKey(wchar_t* dest,std::size_t capacity) {
    return readKey(dest,capacity)!=Source::None;
}

#else
bool configureAgentKey(void*,std::string& message) {
    message="The API key dialog is available on Windows only.";
    return false;
}
bool forgetAgentKey(std::string& message) {
    message="Saved API keys are available on Windows only.";
    return false;
}
std::string agentKeySource() {return {};}
bool copyAgentKey(wchar_t* dest,std::size_t capacity) {
    erase(dest,capacity);
    return false;
}
#endif
} // namespace ghovlz
