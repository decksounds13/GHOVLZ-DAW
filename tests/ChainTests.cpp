#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <limits>
#include <set>

using namespace ghovlz;
namespace {
struct ChainFile {
    std::filesystem::path file = std::filesystem::temp_directory_path() /
        ("ghovlz-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".ghchain.json");
    ~ChainFile() { std::error_code ec; std::filesystem::remove(file, ec); }
};
}

TEST_CASE("Factory chains use ordered native effect presets and include OTT", "[chains]") {
    const auto types = nativeDeviceTypes();
    for (size_t i = 0; i < types.size(); ++i) CHECK(isChainEffect(types[i]) == (i < 14 || (i>=22 && i<30) || types[i]=="tuner"));
    CHECK_FALSE(isChainEffect("vst3"));
    CHECK_FALSE(isChainEffect("missing"));
    REQUIRE(factoryChains().size() >= 8);
    std::set<std::string> names;
    bool ott = false;
    ChainFile temp;
    for (const auto& chain : factoryChains()) {
        INFO(chain.name);
        REQUIRE(names.insert(chain.name).second);
        REQUIRE(chain.devices.size() >= 2);
        std::string error;
        REQUIRE(saveChainFile(temp.file, chain, error));
        EffectChain loaded;
        REQUIRE(loadChainFile(temp.file, loaded, error));
        CHECK(loaded.name == chain.name);
        REQUIRE(loaded.devices.size() == chain.devices.size());
        for (size_t i = 0; i < chain.devices.size(); ++i) {
            const auto& d = chain.devices[i];
            REQUIRE(isChainEffect(d.type));
            CHECK(loaded.devices[i].type == d.type);
            CHECK(loaded.devices[i].params == d.params);
            const auto& bank = factoryPresets(d.type);
            auto p = std::find_if(bank.begin(), bank.end(), [&](const auto& entry) { return entry.params == d.params; });
            REQUIRE(p != bank.end());
            if (d.type == "dyn" && p->name == "OTT") ott = true;
        }
    }
    REQUIRE(ott);
}

TEST_CASE("Effect chains preserve trims, bypass and defaults without project identity", "[chains]") {
    ChainFile temp;
    EffectChain chain{"Test", {DeviceState{}}};
    auto& d = chain.devices.front();
    d.type = "utility";
    d.id = "project-device";
    d.inputTrim = -7;
    d.outputTrim = 3;
    d.bypass = true;
    d.params["gain"] = -4;
    std::string error;
    REQUIRE(saveChainFile(temp.file, chain, error));
    d.params["gain"] = std::numeric_limits<float>::infinity();
    REQUIRE_FALSE(saveChainFile(temp.file, chain, error));
    EffectChain loaded;
    REQUIRE(loadChainFile(temp.file, loaded, error));
    REQUIRE(loaded.devices.size() == 1);
    const auto& effect = loaded.devices.front();
    CHECK(effect.id.empty());
    CHECK(effect.pluginPath.empty());
    CHECK(effect.state.empty());
    CHECK(effect.inputTrim == -7);
    CHECK(effect.outputTrim == 3);
    CHECK(effect.bypass);
    CHECK(effect.params.at("gain") == -4);
    CHECK(effect.params.at("width") == 1);
}

TEST_CASE("Malformed chains leave the destination unchanged", "[chains]") {
    ChainFile temp;
    auto target = factoryChains().front();
    std::string error;
    REQUIRE(saveChainFile(temp.file, factoryChains().back(), error));
    nlohmann::json valid;
    { std::ifstream in(temp.file); in >> valid; }
    auto reject = [&](const std::string& bytes) {
        { std::ofstream out(temp.file, std::ios::binary); out << bytes; }
        REQUIRE_FALSE(loadChainFile(temp.file, target, error));
        CHECK_FALSE(error.empty());
        CHECK(target.name == factoryChains().front().name);
    };
    auto invalid = valid;
    invalid["devices"][0]["type"] = "vst3";
    reject(invalid.dump());
    invalid = valid;
    invalid["devices"][1]["inputTrim"] = 19;
    reject(invalid.dump());
    invalid = valid;
    invalid["devices"][0]["params"].erase("attack");
    reject(invalid.dump());
    invalid = valid;
    invalid["devices"][0]["params"]["attack"] = -1;
    reject(invalid.dump());
    reject("{\"version\":1," + valid.dump().substr(1));
    reject(std::string(257 * 1024, ' '));
    reject(std::string(5000, '['));
}

TEST_CASE("Chain and automation pickers route visible controls on compact and wide desks", "[chains][ui]") {
    using A = Action;
    for (int width : {960, 1440}) {
        const int height = width == 960 ? 620 : 900;
        INFO("Width " << width);
        auto project = std::make_shared<Project>(Project::makeShowcase());
        constexpr int row = 4;
        auto& lead = project->tracks.at(row);
        REQUIRE(lead.devices.at(0).type == "arc");
        const auto synth = lead.devices[0].id;
        const auto effect = lead.devices.at(1).id;
        const auto before = lead.devices.size();
        const std::string laneId = "device:" + effect + ":cutoff";
        Lane cutoff{laneId, {{0, 570}, {1, 2000}}};
        project->automation.push_back(cutoff);
        lead.clips.at(0).automation.push_back(cutoff);
        Engine engine;
        engine.setProject(project);
        engine.prepare(48000, 256);
        Studio s(engine);
        s.select(row, 0);
        Frame frame{&s};
        auto canvas = makeSoftwareCanvas(width, height);
        auto click = [&](A action, int i = -99, int j = -99, int k = -99) {
            INFO("Action " << int(action) << " i=" << i << " j=" << j << " k=" << k);
            paintFrame(*canvas, frame);
            auto match = [&](const Target& h) {
                return h.action == action && (i == -99 || h.row == i) &&
                       (j == -99 || h.index == j) && (k == -99 || h.sub == k);
            };
            auto it = std::find_if(s.targets.begin(), s.targets.end(), match);
            REQUIRE(it != s.targets.end());
            const auto b = it->box;
            REQUIRE((b.x >= 0 && b.y >= 0 && b.x + b.w <= width && b.y + b.h <= height));
            const float x = b.x + b.w * .5f, y = b.y + b.h * .5f;
            REQUIRE(match(s.hit(x, y)));
            s.press(x, y);
            s.release();
        };
        auto hasLane = [&](const auto& lanes) {
            return std::any_of(lanes.begin(), lanes.end(), [&](const Lane& l) {return l.id == laneId;});
        };
        const auto& bank = factoryChains();
        click(A::BrowseChains);
        REQUIRE(s.chainAppend);
        paintFrame(*canvas, frame);
        for (int i=0;i<int(bank.size());++i) {
            INFO(bank[i].name);
            const auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& t){
                return t.action==A::ApplyChain && t.sub==i;
            });
            REQUIRE(it!=s.targets.end());
            const auto b=it->box;
            REQUIRE((b.x>=0 && b.y>=0 && b.x+b.w<=width && b.y+b.h<=height));
            const auto target=s.hit(b.x+b.w*.5f,b.y+b.h*.5f);
            CHECK(target.action==A::ApplyChain);
            CHECK(target.sub==i);
        }
        click(A::ChainMode, 1);
        click(A::ApplyChain, -1, -1, 0);
        REQUIRE_FALSE(s.picking);
        REQUIRE(s.track(row)->devices.size() == before + bank[0].devices.size());
        REQUIRE(s.track(row)->devices[1].id == effect);
        REQUIRE(hasLane(project->automation));
        REQUIRE(hasLane(s.track(row)->clips[0].automation));

        click(A::BrowseChains);
        click(A::ChainMode, 0);
        REQUIRE_FALSE(s.chainAppend);
        click(A::ApplyChain, -1, -1, 1);
        REQUIRE(s.track(row)->devices.size() == 1 + bank[1].devices.size());
        REQUIRE(s.track(row)->devices[0].id == synth);
        REQUIRE_FALSE(hasLane(project->automation));
        REQUIRE_FALSE(hasLane(s.track(row)->clips[0].automation));
        s.run(A::Undo);
        REQUIRE(s.track(row)->devices.size() == before + bank[0].devices.size());
        REQUIRE(hasLane(project->automation));
        REQUIRE(hasLane(s.track(row)->clips[0].automation));
        s.run(A::Undo);
        REQUIRE(s.track(row)->devices.size() == before);

        click(A::ToggleAutomation);
        click(A::BrowseAutomation);
        REQUIRE(s.automationSlot == 0);
        click(A::AutomationPage, 1, 1);
        REQUIRE(s.automationSlot == 1);
        click(A::AutomationPage, -1, 1);
        click(A::AutomationPage, 1, -1);
        REQUIRE(s.automationPage == 1);
        click(A::SelectAutomation, row, 0, 18);
        REQUIRE_FALSE(s.picking);
        REQUIRE(s.automationDevice == synth);
        REQUIRE(engine.device(synth) != nullptr);
        REQUIRE(s.automationKey == engine.device(synth)->params.at(18).id);
        REQUIRE(s.automationParam == 2);
        click(A::BrowseAutomation);
        REQUIRE(s.automationPage == 1);
        click(A::AutomationPage, -1, -1);
        click(A::SelectAutomation, row, 0, -2);
        CHECK(s.automationKey == "@output");
    }
}
