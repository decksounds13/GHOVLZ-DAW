#include "dsp/Chains.h"
#include "dsp/AnalogCompatibility.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string_view>

namespace ghovlz {

bool isChainEffect(const std::string& type) {
    static constexpr std::string_view types[] = {
        "utility", "eq", "dyn", "compressor", "limiter", "gate", "saturator",
        "filter", "delay", "reverb", "chorus", "flanger", "phaser", "analyzer", "tape", "analog",
        "deesser", "transient", "imager", "autopan", "clipper", "crusher", "tuner"
    };
    return std::find(std::begin(types), std::end(types), type) != std::end(types);
}

namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
constexpr size_t maxBytes = 256 * 1024, maxEffects = 32;

DeviceState fx(const std::string& type, const std::string& preset) {
    const auto& bank = factoryPresets(type);
    auto it = std::find_if(bank.begin(), bank.end(), [&](const FactoryPreset& p) { return p.name == preset; });
    if (it == bank.end()) throw std::logic_error("Unknown factory preset " + type + " / " + preset);
    DeviceState d;
    d.type = type;
    d.name = deviceDisplayName(type);
    d.params = it->params;
    return d;
}

float number(const Json& node, float min, float max, bool discrete = false) {
    if (!node.is_number()) throw std::runtime_error("Expected a numeric effect control");
    const double v = node.get<double>();
    if (!std::isfinite(v) || v < min || v > max || (discrete && v != std::trunc(v)))
        throw std::runtime_error("Effect control is outside its range");
    return static_cast<float>(v);
}

void validateHeader(const std::string& name, size_t count) {
    if (name.size() > 240 || name.find_first_not_of(' ') == std::string::npos ||
        std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; }))
        throw std::runtime_error("Invalid chain name");
    if (count < 1 || count > maxEffects) throw std::runtime_error("Chains must contain 1 to 32 effects");
}

// Both directions use the same validation. Projects may omit unchanged
// controls, but a portable chain always records the entire parameter map.
DeviceState decodeDevice(const Json& item, bool allowDefaults) {
    if (!item.is_object() || item.size() != 5 || !item.at("params").is_object())
        throw std::runtime_error("Invalid chain device");
    DeviceState d;
    d.type = item.at("type").get<std::string>();
    if (!isChainEffect(d.type)) throw std::runtime_error("Chains only support native audio effects");
    d.inputTrim = number(item.at("inputTrim"), -36, 18);
    d.outputTrim = number(item.at("outputTrim"), -36, 18);
    d.bypass = item.at("bypass").get<bool>();
    const auto device = createDevice(d.type);
    d.name = deviceDisplayName(d.type);
    auto params = item.at("params");
    if (!allowDefaults && d.type=="analog") completeClassicAnalog(params);
    size_t found = 0;
    for (const auto& p : device->params) {
        const auto it = params.find(p.id);
        if (it == params.end()) {
            const bool oldDrive=d.type=="saturator" && params.size()==4 && &p>=device->params.data()+4;
            if (!allowDefaults && !oldDrive) throw std::runtime_error("Incomplete chain parameters for " + d.name);
            d.params.emplace(p.id, p.target.load());
        } else {
            ++found;
            d.params.emplace(p.id, number(*it, p.minV, p.maxV, !p.choices.empty()));
        }
    }
    if (found != params.size()) throw std::runtime_error("Unknown effect parameter in " + d.name);
    return d;
}

void writeChain(const fs::path& path, const std::string& data) {
    if (data.size() > maxBytes) throw std::runtime_error("Chain exceeds 256 KiB");
    auto temp = path;
    temp += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
    FILE* out = nullptr;
#ifdef _WIN32
    _wfopen_s(&out, temp.c_str(), L"wbx");
#else
    out = std::fopen(temp.c_str(), "wbx");
#endif
    if (!out) throw std::runtime_error("Cannot write chain to this folder");
    const auto written = std::fwrite(data.data(), 1, data.size(), out);
    std::error_code ec;
    if (std::fclose(out) == 0 && written == data.size()) {
        fs::rename(temp, path, ec);
        if (!ec) return;
    }
    fs::remove(temp, ec);
    throw std::runtime_error("Could not replace chain file");
}
} // namespace

const std::vector<EffectChain>& factoryChains() {
    static const std::vector<EffectChain> chains{
        {"Lead Vocal", {fx("gate","Quiet Pauses"), fx("eq","Vocal Clarity"),
                        fx("compressor","Vocal Leveler"), fx("dyn","Tame Highs"), fx("reverb","Small Room")}},
        {"Drum Bus", {fx("dyn","Drum Punch"), fx("saturator","Drum Crunch"), fx("limiter","Fast Drums")}},
        {"Kick Focus", {fx("eq","Kick Definition"), fx("compressor","Parallel Drums"), fx("limiter","Fast Drums")}},
        {"Mono Bass", {fx("utility","Mono Check"), fx("saturator","Bass Harmonics"),
                       fx("dyn","Bass Control"), fx("limiter","Bass Control")}},
        {"OTT Lead", {fx("filter","Cut Rumble"), fx("dyn","OTT"), fx("chorus","Light Double"),
                      fx("delay","Vocal Repeat"), fx("limiter","Peak Catch -1 dB")}},
        {"Wide Pad", {fx("filter","Cut Rumble"), fx("chorus","Slow Ensemble"),
                      fx("phaser","Slow Drift"), fx("reverb","Dark Hall")}},
        {"Tape Keys", {fx("filter","Muffled Piano"), fx("saturator","Warm Bus"),
                       fx("chorus","Tape Flutter"), fx("reverb","Bright Chamber")}},
        {"Radio Echo", {fx("eq","Radio Band"), fx("saturator","Warm Bus"), fx("delay","Slapback")}},
        {"Dub Send", {fx("filter","Cut Rumble"), fx("delay","Echo Send"),
                      fx("flanger","Soft Comb"), fx("reverb","Dark Hall")}},
        {"Four Band Colour", {fx("tape","Studio 15"), fx("analog","Stereo Circuit")}},
        {"Reel to Console", {fx("tape","Studio 15"), fx("analog","Moving Console")}},
        {"Guitar Colour", {fx("filter","Cut Rumble"), fx("analog","Amp Bloom"), fx("tape","Fast Reel")}},
        {"Vocal Control", {fx("deesser","Vocal S"), fx("compressor","Vocal Leveler"), fx("tape","Fast Reel")}},
        {"Drum Edge", {fx("transient","Extra Snap"), fx("clipper","Drum Caps")}},
        {"Moving Keys", {fx("crusher","Vintage Keys"), fx("autopan","Slow Sway"), fx("imager","Open Sides")}},
        {"Mix Bus", {fx("compressor","Bus Glue"), fx("saturator","Warm Bus"),
                     fx("limiter","Peak Catch -1 dB"), fx("analyzer","Default")}}
    };
    return chains;
}

bool saveChainFile(const fs::path& path, const EffectChain& chain, std::string& error) {
    error.clear();
    try {
        validateHeader(chain.name, chain.devices.size());
        Json devices = Json::array();
        for (const auto& d : chain.devices) {
            Json item{{"type", d.type}, {"inputTrim", d.inputTrim}, {"outputTrim", d.outputTrim},
                      {"bypass", d.bypass}, {"params", d.params}};
            item["params"] = decodeDevice(item, true).params;
            devices.push_back(std::move(item));
        }
        const Json data{{"version", 1}, {"name", chain.name}, {"devices", std::move(devices)}};
        writeChain(path, data.dump(2) + '\n');
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

bool loadChainFile(const fs::path& path, EffectChain& chain, std::string& error) {
    error.clear();
    try {
        if (!fs::is_regular_file(path)) throw std::runtime_error("Cannot open chain file");
        const auto size = fs::file_size(path);
        if (!size || size > maxBytes) throw std::runtime_error("Chain is empty or exceeds 256 KiB");
        std::ifstream in(path, std::ios::binary);
        std::string bytes(static_cast<size_t>(size), '\0');
        if (!in.read(bytes.data(), static_cast<std::streamsize>(size)) || in.peek() != EOF ||
            in.bad() || bytes.find('\0') != std::string::npos)
            throw std::runtime_error("Cannot read chain file");
        std::array<std::set<std::string>, 5> keys;
        const auto data = Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json& token) {
            using Event = Json::parse_event_t;
            if (depth > 4 || (event == Event::array_start && depth != 1) ||
                (event == Event::object_start && depth > 3))
                throw std::runtime_error("Invalid chain structure");
            if (event == Event::object_start) keys[depth + 1].clear();
            if (event == Event::key && !keys[depth].insert(token.get<std::string>()).second)
                throw std::runtime_error("Duplicate key in chain");
            return true;
        });
        if (!data.is_object() || data.size() != 3 || !data.at("version").is_number_integer() ||
            data.at("version") != 1 || !data.at("devices").is_array())
            throw std::runtime_error("Unsupported chain format");
        EffectChain result;
        result.name = data.at("name").get<std::string>();
        const auto& devices = data.at("devices");
        validateHeader(result.name, devices.size());
        for (const auto& item : devices) result.devices.push_back(decodeDevice(item, false));
        chain = std::move(result);
        return true;
    } catch (const Json::exception&) {
        error = "Invalid effect chain JSON";
    } catch (const std::exception& e) {
        error = e.what();
    }
    return false;
}
} // namespace ghovlz
