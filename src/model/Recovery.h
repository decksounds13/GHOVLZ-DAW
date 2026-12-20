#pragma once
#include "model/Project.h"
#include <filesystem>
#include <future>
#include <memory>

namespace ghovlz {
// One private directory per live document. Only the UI takes a model snapshot.
// Background I/O shares immutable media, never the engine or a plug-in instance.
class Recovery {
public:
    explicit Recovery(std::filesystem::path root);
    ~Recovery();
    Recovery(const Recovery&)=delete;
    Recovery& operator=(const Recovery&)=delete;
    enum class Result { None, Writing, Ready, Failed, Cleared };
    Result tick(const Project& project, uint64_t generation, uint64_t version,
                bool dirty, bool safe, uint64_t milliseconds,bool force=false);
    std::string interrupted() const;
    void resolved(const std::string& source) const;
    void discard();
    bool busy() const { return pending_.valid(); }
    bool ready() const { return saved_; }
    bool current(uint64_t version) const { return saved_ && committed_==version; }
private:
    struct Lock;
    std::filesystem::path root_,draft_;
    std::unique_ptr<Lock> lock_;
    std::future<bool> pending_;
    uint64_t generation_=0, writing_=0, committed_=0, next_=0;
    bool saved_=false,scheduled_=false,retire_=false;
    bool start();
    void removeDraft();
};
} // namespace ghovlz
