#include "model/Recovery.h"
#include <chrono>
#include <fstream>
#include <system_error>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ghovlz {
namespace fs=std::filesystem;
namespace {
std::string nameOf(const fs::path& p) {
    const auto u=p.u8string();
    return {u.begin(),u.end()};
}
}
struct Recovery::Lock {
#ifdef _WIN32
    HANDLE handle=INVALID_HANDLE_VALUE;
    explicit Lock(const fs::path& file) {
        handle=CreateFileW(file.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    }
    bool valid() const {return handle!=INVALID_HANDLE_VALUE;}
    ~Lock(){if(valid()) CloseHandle(handle);}
#else
    int fd=-1;
    explicit Lock(const fs::path& file) {
        fd=::open(file.c_str(),O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);
        if(fd>=0 && flock(fd,LOCK_EX|LOCK_NB)!=0) {::close(fd);fd=-1;}
    }
    bool valid() const {return fd>=0;}
    ~Lock(){if(valid()) ::close(fd);}
#endif
};

Recovery::Recovery(fs::path root):root_(std::move(root)) {}
Recovery::~Recovery() {
    // A non-graceful shutdown should leave the last complete manifest available.
    if(pending_.valid()) pending_.wait();
}
bool Recovery::start() {
    if(lock_) return true;
    if(root_.empty()) return false;
    fs::create_directories(root_);
    auto id=std::chrono::system_clock::now().time_since_epoch().count();
    for(int i=0;i<32;++i) {
        auto dir=root_/("draft-"+std::to_string(id+i));
        if(!fs::create_directory(dir)) continue;
        auto lock=std::make_unique<Lock>(dir/"active.lock");
        if(!lock->valid()) return false;
        draft_=dir;lock_=std::move(lock);
        return true;
    }
    return false;
}
std::string Recovery::interrupted() const try {
    if(root_.empty() || !fs::is_directory(root_)) return {};
    fs::file_time_type newest=fs::file_time_type::min();
    std::string candidate;
    for(const auto& entry:fs::directory_iterator(root_)) {
        const auto& d=entry.path();
        if(d==draft_ || !nameOf(d.filename()).starts_with("draft-") || entry.is_symlink() || !entry.is_directory()) continue;
        std::error_code ec;
        auto manifest=d/"project.json";
        if(!fs::is_regular_file(manifest,ec) || fs::is_symlink(manifest,ec) ||
           fs::exists(d/"resolved",ec) || !fs::is_regular_file(d/"active.lock",ec)) continue;
        Lock probe(d/"active.lock");
        if(!probe.valid()) continue;
        auto edited=fs::last_write_time(manifest,ec);
        if(!ec && edited>newest) {newest=edited;candidate=nameOf(d);}
    }
    return candidate;
} catch(...) {return {};}
void Recovery::resolved(const std::string& source) const {
    const auto d=fs::u8path(source);
    if(source.empty() || d.parent_path()!=root_ || !nameOf(d.filename()).starts_with("draft-")) return;
    std::error_code ec;
    if(!fs::is_symlink(d,ec)) fs::create_directory(d/"resolved",ec);
}
void Recovery::removeDraft() {
    // Only remove files in the new, locked directory owned by this instance.
    // Never clean other sessions, recovered copies or user project folders.
    if(lock_ && draft_.parent_path()==root_) {
        std::error_code ec;
        fs::create_directory(draft_/"resolved",ec);
        const auto audio=draft_/"audio";
        if(!fs::is_symlink(audio,ec) && fs::is_directory(audio,ec)) {
            fs::directory_iterator it(audio,ec), end;
            while(!ec && it!=end) {
                const auto path=it->path();
                it.increment(ec);
                if(path.extension()==".wav") {std::error_code ignored;fs::remove(path,ignored);}
            }
            fs::remove(audio,ec);
        }
        fs::remove(draft_/"project.json",ec);
        fs::remove(draft_/"project.previous.json",ec);
        lock_.reset();
        fs::remove(draft_/"active.lock",ec);
        fs::remove(draft_/"resolved",ec);
        fs::remove(draft_,ec);
        draft_.clear();
    }
    saved_=scheduled_=retire_=false;next_=committed_=0;
}
void Recovery::discard() {
    if(pending_.valid()) pending_.wait();
    pending_={};
    removeDraft();
}
Recovery::Result Recovery::tick(const Project& project,uint64_t generation,uint64_t version,
                               bool dirty,bool safe,uint64_t now,bool force) try {
    if(generation!=generation_ || !dirty) retire_=true;
    Result result=Result::None;
    if(pending_.valid()) {
        if(pending_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return result;
        const bool ok=pending_.get();
        if(ok) {committed_=writing_;saved_=true;}
        result=ok?Result::Ready:Result::Failed;
        next_=now+(ok?60000:15000);
    }
    if(retire_) {
        const bool had=bool(lock_) || scheduled_;
        removeDraft();
        generation_=generation;
        if(had) result=Result::Cleared;
    }
    if(!dirty || (saved_ && version==committed_ && !force)) return result;
    if(!scheduled_) {scheduled_=true;next_=now+5000;}
    if(!safe || (!force && now<next_)) return result;
    next_=now+15000;
    if(!start()) return Result::Failed;
    writing_=version;
    pending_=std::async(std::launch::async,[copy=project,dir=nameOf(draft_)]{
        return copy.saveToFolder(dir);
    });
    return Result::Writing;
} catch(...) {
    next_=now+15000;
    return Result::Failed;
}
} // namespace ghovlz
