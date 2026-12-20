#include "host/AuditionWorker.h"
#include "host/AuditionProtocol.h"
#include "model/Project.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

namespace ghovlz {
namespace {
using namespace audition;
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;

File channel() {
#if defined(_WIN32)
    // The CRT's tmpfile() can require write access to the volume root.
    // No share mode, no overwrite and delete-on-close even on a crash.
    auto name=fs::temp_directory_path()/(L"gh-audition-"+std::to_wstring(GetCurrentProcessId())+L"-"+
              std::to_wstring(GetCurrentThreadId())+L"-"+std::to_wstring(Clock::now().time_since_epoch().count()));
    HANDLE h=CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,
                         FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
    if(h==INVALID_HANDLE_VALUE) return adopt(-1);
    const int fd=_open_osfhandle(reinterpret_cast<intptr_t>(h),_O_RDWR|_O_BINARY|_O_NOINHERIT);
    if(fd<0) CloseHandle(h);
    return adopt(fd);
#else
    File file(std::tmpfile(),std::fclose);
    if(file && fcntl(fileno(file.get()),F_SETFD,FD_CLOEXEC)<0) file.reset();
    return file;
#endif
}

bool launch(const std::string& scanner,std::FILE* file,std::stop_token cancel,std::string& error) {
    error="Cannot start the plug-in preview helper";
    const auto deadline=Clock::now()+std::chrono::seconds(20);
    auto interrupted=[&] {
        if(cancel.stop_requested()) error="Preview cancelled";
        else if(Clock::now()>=deadline) error="Plug-in preview timed out";
        else return false;
        return true;
    };
    if(interrupted()) return false;
#if defined(_WIN32)
    struct Handle {
        HANDLE h=nullptr;
        ~Handle() {if(h) CloseHandle(h);}
    };
    const auto exe=fs::u8path(scanner).wstring();
    Handle process;
    {
        Handle copy;
        const HANDLE fileHandle=reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(file)));
        if(!DuplicateHandle(GetCurrentProcess(),fileHandle,GetCurrentProcess(),&copy.h,0,TRUE,DUPLICATE_SAME_ACCESS))
            return false;
        auto cmd=L"\""+exe+L"\" --ghovlz-audition "+std::to_wstring(reinterpret_cast<uintptr_t>(copy.h));
        // Only the exchange file can cross into a third-party plug-in.
        STARTUPINFOEXW info{};
        info.StartupInfo.cb=sizeof(info);
        SIZE_T bytes=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
        std::vector<unsigned char> buffer(bytes);
        info.lpAttributeList=reinterpret_cast<PPROC_THREAD_ATTRIBUTE_LIST>(buffer.data());
        if(!InitializeProcThreadAttributeList(info.lpAttributeList,1,0,&bytes)) return false;
        PROCESS_INFORMATION pi{};
        const bool started=UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
              &copy.h,sizeof(copy.h),nullptr,nullptr) &&
            CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,
                           nullptr,nullptr,&info.StartupInfo,&pi);
        DeleteProcThreadAttributeList(info.lpAttributeList);
        if(!started) return false;
        CloseHandle(pi.hThread);
        process.h=pi.hProcess;
    }
    error="Plug-in preview helper closed unexpectedly";
    for(;;) {
        const auto wait=WaitForSingleObject(process.h,10);
        if(interrupted() || wait==WAIT_FAILED) {
            TerminateProcess(process.h,1);
            WaitForSingleObject(process.h,1000);
            return false;
        }
        if(wait==WAIT_TIMEOUT) continue;
        DWORD code=1;
        return wait==WAIT_OBJECT_0 && GetExitCodeProcess(process.h,&code) && code==0;
    }
#else
    const int fd=fileno(file);
    const int childFd=fd==3?4:3;
    std::string arg=std::to_string(childFd);
    char mode[]="--ghovlz-audition";
    char* argv[]{const_cast<char*>(scanner.c_str()),mode,arg.data(),nullptr};
    posix_spawn_file_actions_t actions{};
    if(posix_spawn_file_actions_init(&actions)) return false;
    pid_t pid{};
    const bool started=!posix_spawn_file_actions_adddup2(&actions,fd,childFd) &&
        !posix_spawn(&pid,scanner.c_str(),&actions,nullptr,argv,environ);
    posix_spawn_file_actions_destroy(&actions);
    if(!started) return false;
    error="Plug-in preview helper closed unexpectedly";
    for(;;) {
        int status=0;
        const auto done=waitpid(pid,&status,WNOHANG);
        if(done==pid) return WIFEXITED(status) && WEXITSTATUS(status)==0;
        if(done<0 && errno!=EINTR) return false;
        if(interrupted()) {
            kill(pid,SIGKILL);
            while(waitpid(pid,&status,0)<0 && errno==EINTR) {}
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
#endif
}

bool exchangePacket(const std::string& scanner,const std::string& plugin,
                    const Json& requestInfo,const std::string& state,
                    std::stop_token cancel,Packet& response,std::string& error) {
    if(cancel.stop_requested()) {error="Preview cancelled";return false;}
    const auto valid=[](const std::string& s){
        return !s.empty() && s.find_first_of("\r\n\"\0",0,4)==std::string::npos && fs::u8path(s).is_absolute();
    };
    if(!valid(scanner) || !valid(plugin)) {error="Missing scanner or plug-in path";return false;}
    auto file=channel();
    if(!file || !audition::write(file.get(),request,requestInfo,state)) {
        error="Cannot prepare the plug-in preview";
        return false;
    }
    if(!launch(scanner,file.get(),cancel,error)) return false;
    if(!audition::read(file.get(),reply,response)) {error="Invalid preview reply";return false;}
    if(cancel.stop_requested()) {error="Preview cancelled";return false;}
    error=response.meta.value("error",std::string{});
    return error.empty();
}

bool resolve(const std::string& scanner,DeviceState& state,bool instrument,int rate,double bpm,
             std::stop_token cancel,std::string& error,std::shared_ptr<const Media>* preview) {
    try {
        const Json info={{"action",preview?"render":"resolve"},{"path",state.pluginPath},{"params",state.params},
                         {"name",state.name},{"instrument",instrument},{"rate",rate},{"bpm",bpm}};
        Packet result;
        if(!exchangePacket(scanner,state.pluginPath,info,state.state,cancel,result,error)) return false;
        auto values=result.meta.at("params").get<decltype(state.params)>();
        for(const auto& [id,value]:values) if(id.empty() || !std::isfinite(value) || value<0 || value>1) {
            error="Invalid plug-in parameter";
            return false;
        }
        if(preview) {
            if(result.samples.empty() || result.samples.size()>size_t(rate)*16 ||
               !std::all_of(result.samples.begin(),result.samples.end(),[](float sample) {
                   return std::isfinite(sample) && std::abs(sample)<=1.f;
               })) {
                error="Invalid preview audio";
                return false;
            }
            auto clip=std::make_shared<Media>();
            clip->sampleRate=rate;clip->channels=2;
            clip->interleaved=std::move(result.samples);
            *preview=std::move(clip);
        }
        state.state=std::move(result.state);
        state.params=std::move(values);
        return true;
    } catch(const std::exception&) {
        error="Cannot read plug-in preset";
        return false;
    }
}
} // namespace

std::vector<std::string> queryPluginPrograms(const std::string& scanner,const std::string& plugin,
                                             std::stop_token cancel,std::string& error) {
    try {
        Packet result;
        if(!exchangePacket(scanner,plugin,{{"action","list"},{"path",plugin}},{},cancel,result,error)) return {};
        return result.meta.at("programs").get<std::vector<std::string>>();
    } catch(const std::exception&) {
        error="Cannot read plug-in programs";
        return {};
    }
}

bool resolvePluginPreset(const std::string& scanner,DeviceState& state,std::stop_token cancel,std::string& error) {
    return resolve(scanner,state,false,0,0,cancel,error,nullptr);
}

std::shared_ptr<const Media> auditionPlugin(const std::string& scanner,DeviceState& state,
                                            bool instrument,int rate,double bpm,
                                            std::stop_token cancel,std::string& error) {
    if(rate<8000 || rate>192000 || !std::isfinite(bpm) || bpm<=0) {error="Invalid preview format";return {};}
    std::shared_ptr<const Media> preview;
    if(!resolve(scanner,state,instrument,rate,bpm,cancel,error,&preview)) return {};
    return preview;
}
} // namespace ghovlz
