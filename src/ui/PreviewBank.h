#pragma once
#include "model/Project.h"
#include "ui/DeviceSearch.h"
#include <future>
#include <stop_token>

namespace ghovlz {

// Catalog entries keep their 1000 + index IDs. Imported rows only exist in
// the active bank and are retired before replacing its immutable snapshot.
inline constexpr int bankBase=1'000'000;
struct PreviewBank {
    enum Source {Stock,User,Chains,Vst,Racks};
    struct Entry {
        SearchItem item;
        std::vector<DeviceState> devices;
        bool instrument=false;
    };
    struct Location {
        std::string path,plugin;
        bool operator==(const Location&) const=default;
    };
    struct Results {
        std::vector<Entry> rows;
        std::string warning;
        int skipped=0;
    };
    struct Insertion {
        DeviceState state;
        std::string error,destination;
        int channel=-1,slot=-1;
        uint64_t generation=0,revision=0;
    };
    int source=Stock;
    std::string scanner,config;
    std::vector<Location> locations;
    PluginEntry provider;
    std::vector<Entry> rows;
    bool pending=false;
    std::future<Results> index;
    std::stop_source cancel;
    std::future<Insertion> insertion;
    std::stop_source cancelInsert;
    ~PreviewBank() {cancel.request_stop();cancelInsert.request_stop();}
    bool listingPlugins() const {return source==Vst && provider.path.empty();}
    const Entry* find(int id) const {
        return id>=bankBase && id-bankBase<int(rows.size())?&rows[id-bankBase]:nullptr;
    }
    void read(const std::string& file);
    bool remember(Location location);
    static int fileKind(const std::string& path);
    static Results collect(int source,std::vector<Location> paths,PluginEntry plugin,
                           std::string scanner,std::stop_token cancel);
};

} // namespace ghovlz
