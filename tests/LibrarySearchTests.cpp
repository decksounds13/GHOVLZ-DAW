#include "ui/Studio.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include "dsp/Devices.h"

using namespace ghovlz;

namespace {
struct LibraryDesk {
    Engine engine;
    Studio s;
    Engine& open() {
        engine.setProject(std::make_shared<Project>(Project::makeEmpty()));
        return engine;
    }
    LibraryDesk():s(open()) {
        auto snapshot=std::make_shared<PluginCatalogState>();
        snapshot->entries={
            {"C:/Audio/Delays/Glass.vst3","Glass","Amber","Fx|Delay"},
            {"C:/Audio/Missing.dll","Missing","Clipped","Fx","Probe failed",true,true},
            {"C:/Audio/Echo.dll","Echo","Slate","Fx|Delay","",true,false},
            {"C:/Audio/Arcadia.vst3","Arcadia","Violet","Instrument|Synth"},
            {"C:/Audio/Echo/Unit.vst3","Unit","Slate","Fx"},
            {"C:/Audio/Blank.vst3","Blank","Echo","Fx"}
        };
        s.plugins=snapshot;
    }
};

template<class T>
bool includes(const std::vector<T>& values,const T& expected) {
    return std::find(values.begin(),values.end(),expected)!=values.end();
}
}

TEST_CASE("The combined library exposes both sources early and preserves catalog indices","[library]") {
    LibraryDesk desk;
    auto& s=desk.s;
    const auto& all=s.libraryResults();
    REQUIRE(all.size()==nativeDeviceTypes().size()+5);
    CHECK(all.front()==20);
    CHECK(std::find(all.begin(),all.end(),1000)-all.begin()<8);
    CHECK_FALSE(includes(all,1001));
    CHECK(includes(all,1005));
    const auto* data=all.data();
    CHECK(s.librarySuggestions().size()<=4);
    CHECK(s.libraryResults().data()==data);
    s.libraryFilter=1;
    const auto& native=s.libraryResults();
    REQUIRE(native.size()==nativeDeviceTypes().size());
    CHECK(native.front()==20);
    CHECK(native[1]==14);
    CHECK(native[2]==21);
    CHECK(native[8]==0);
    s.libraryFilter=2;
    CHECK(s.libraryResults()==std::vector<int>{1000,1002,1003,1004,1005});
    s.nativeQuery="Missing";
    CHECK(s.libraryResults().empty());
    CHECK(s.librarySuggestions().empty());
}

TEST_CASE("Relevance favors exact device names before prefixes, vendor names and path hits","[library]") {
    LibraryDesk desk;
    auto& s=desk.s;
    s.nativeQuery="aRc";
    const auto& arc=s.libraryResults();
    REQUIRE(arc.size()>=2);
    CHECK(arc[0]==20);
    CHECK(arc[1]==1003);
    s.nativeQuery="echo";
    const auto& echo=s.libraryResults();
    REQUIRE(echo.size()==4);
    CHECK(echo.front()==1002);
    CHECK(echo.back()==1004);
    CHECK(includes(echo,8)); // Native Delay, matched through its factory tags.
    CHECK(includes(echo,1005));
    s.nativeQuery="  OTT   multiBand   ";
    CHECK(s.libraryResults()==std::vector<int>{2});
    s.nativeQuery="EQUALISER phase";
    CHECK(s.libraryResults()==std::vector<int>{1});
    s.nativeQuery="AMBer Vst3 #delay glass";
    CHECK(s.libraryResults()==std::vector<int>{1000});
    s.nativeQuery="SLATE VST2 delay";
    CHECK(s.libraryResults()==std::vector<int>{1002});
    s.nativeQuery="native synth analog";
    CHECK(s.libraryResults()==std::vector<int>{20});
}

TEST_CASE("Library filters, tag revisions and favorites invalidate results and completion together","[library]") {
    LibraryDesk desk;
    auto& s=desk.s;
    const auto key=pluginSearchItem(s.plugins->entries[2]).key;
    s.nativeQuery="#midni";
    CHECK(s.libraryResults().empty());
    CHECK(s.librarySuggestions().empty());
    REQUIRE(s.deviceSearch.toggleTag("arc","midnight"));
    REQUIRE(s.deviceSearch.toggleTag(key,"midnight"));
    CHECK(s.libraryResults()==std::vector<int>{20,1002});
    CHECK(s.librarySuggestions()==std::vector<std::string>{"#midnight"});
    s.nativeFavoritesOnly=true;
    CHECK(s.libraryResults()==std::vector<int>{1002});
    s.deviceSearch.favorites.insert("arc");
    CHECK(s.libraryResults()==std::vector<int>{20,1002});
    s.libraryFilter=1;
    CHECK(s.libraryResults()==std::vector<int>{20});
    s.deviceSearch.favorites.clear();
    CHECK(s.libraryResults().empty());
    CHECK(s.librarySuggestions().empty());
    s.libraryFilter=2;
    CHECK(s.libraryResults()==std::vector<int>{1002});
    REQUIRE(s.deviceSearch.toggleTag(key,"midnight"));
    CHECK(s.libraryResults().empty());
    CHECK(s.librarySuggestions().empty());
    CHECK_FALSE(s.dirty);
    CHECK(s.past.empty());
}

TEST_CASE("Autocomplete spans both sources and respects complete preceding search terms","[library]") {
    LibraryDesk desk;
    auto& s=desk.s;
    s.nativeQuery="ar";
    auto suggestions=s.librarySuggestions();
    CHECK(includes(suggestions,std::string("ARC")));
    CHECK(includes(suggestions,std::string("Arcadia")));
    CHECK(suggestions.size()<=4);
    s.nativeQuery="Violet #sy";
    REQUIRE(s.librarySuggestions()==std::vector<std::string>{"#synth"});
    s.nativeQuery=completeQuery(s.nativeQuery,s.librarySuggestions().front());
    CHECK(s.libraryResults()==std::vector<int>{1003});
    s.libraryFilter=1;
    CHECK(s.librarySuggestions().empty());
    s.nativeQuery="clipped";
    s.libraryFilter=0;
    CHECK(s.librarySuggestions().empty());
}

TEST_CASE("Immutable rescans update both browsers even when the item count stays constant","[library]") {
    LibraryDesk desk;
    auto& s=desk.s;
    const auto key=pluginSearchItem(s.plugins->entries[2]).key;
    REQUIRE(s.deviceSearch.toggleTag(key,"dub"));
    s.nativeQuery="#dub";
    s.pluginQuery="Slate vst2";
    REQUIRE(s.libraryResults()==std::vector<int>{1002});
    REQUIRE(s.pluginResults()==std::vector<int>{2});
    auto next=std::make_shared<PluginCatalogState>(*s.plugins);
    std::swap(next->entries[0],next->entries[2]);
    next->entries[0].favorite=false;
    s.plugins=next;
    CHECK(s.libraryResults()==std::vector<int>{1000});
    CHECK(s.pluginResults()==std::vector<int>{0});
    s.nativeFavoritesOnly=true;
    CHECK(s.libraryResults().empty());
    auto last=std::make_shared<PluginCatalogState>(*next);
    last->entries[0].favorite=true;
    s.plugins=last;
    CHECK(s.pluginResults()==std::vector<int>{0});
    CHECK(s.libraryResults()==std::vector<int>{1000});
}
