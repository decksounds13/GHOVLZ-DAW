#include "dsp/PresetFile.h"
#include "dsp/AnalogCompatibility.h"
#include "dsp/Devices.h"
#include "dsp/Arc.h"
#include "dsp/WaveData.h"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <stdexcept>

namespace ghovlz {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
size_t limit(const Device& d) {return d.type=="arc"?9*1024*1024:32*1024;}

bool supported(const Device& device) {
    static const auto types = nativeDeviceTypes();
    return !device.params.empty() && std::find(types.begin(), types.end(), device.type) != types.end();
}

bool valid(const Param& p, double value) {
    return std::isfinite(value) && value >= p.minV && value <= p.maxV &&
           ((p.choices.empty() && p.id != "order") || std::trunc(value) == value);
}

// Create exclusively in the destination directory so an interrupted write
// cannot damage an existing preset or overwrite an unrelated temporary file.
bool replaceFile(const fs::path& path, const std::string& bytes) {
    auto temp = path;
    temp += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
#if defined(_WIN32)
    FILE* out = nullptr;
    if (_wfopen_s(&out, temp.c_str(), L"wbx") != 0) return false;
#else
    FILE* out = std::fopen(temp.c_str(), "wbx");
#endif
    if (!out) return false;
    const auto written = std::fwrite(bytes.data(), 1, bytes.size(), out);
    const bool closed = std::fclose(out) == 0;
    std::error_code ec;
    if (closed && written == bytes.size()) {
        fs::rename(temp, path, ec);
        if (!ec) return true;
    }
    fs::remove(temp, ec);
    return false;
}
} // namespace

bool savePresetFile(const fs::path& path, const Device& device, std::string& error) {
    error.clear();
    try {
        if (!supported(device)) throw std::runtime_error("Select a native device with parameters");
        Json params = Json::object();
        for (const auto& p : device.params) {
            const float value = p.target.load(std::memory_order_relaxed);
            if (!valid(p, value) || params.contains(p.id))
                throw std::runtime_error("Invalid device parameter " + p.id);
            params[p.id] = value;
        }
        Json preset{{"version", 1}, {"type", device.type}, {"params", std::move(params)}};
        if(device.type=="arc") {
            auto tables=device.pluginState();
            if(!tables.empty()) {preset["version"]=2;preset["tables"]=std::move(tables);}
        }
        const auto bytes = preset.dump(2) + '\n';
        if (bytes.size() > limit(device)) throw std::runtime_error("Preset exceeds the device size limit");
        if (!replaceFile(path, bytes)) throw std::runtime_error("Cannot save preset. Check folder permissions.");
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

bool loadPresetFile(const fs::path& path, const Device& device,
                    std::map<std::string, float>& values, std::string& error,bool arcFile,std::string* tables) {
    error.clear();
    try {
        if (!supported(device)) throw std::runtime_error("Select a native device with parameters");
        if (!fs::is_regular_file(path)) throw std::runtime_error("Cannot open preset file");
        const auto size = fs::file_size(path);
        if (size == 0 || size > limit(device)) throw std::runtime_error("Preset is empty or exceeds the device size limit");
        std::ifstream in(path, std::ios::binary);
        std::string bytes(static_cast<size_t>(size), '\0');
        if (!in.read(bytes.data(), static_cast<std::streamsize>(size)) || in.peek() != EOF ||
            in.bad() || bytes.find('\0') != std::string::npos)
            throw std::runtime_error("Cannot read preset file");
        std::set<std::string> keys[3];
        auto preset = Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json& token) {
            if (depth > 2 || event == Json::parse_event_t::array_start ||
                (event == Json::parse_event_t::key && !keys[depth].insert(token.get<std::string>()).second))
                throw std::runtime_error("Invalid preset structure");
            return true;
        });
        const bool wt=device.type=="arc" && preset.contains("tables");
        if (!preset.is_object() || preset.size() != (wt?4:3) || !preset.at("version").is_number_integer() ||
            preset.at("version") != (wt?2:1)) throw std::runtime_error("Unsupported preset format");
        std::string encoded;
        if(wt) {
            encoded=preset.at("tables").get<std::string>();
            WaveSet waves;
            if(!tables || encoded.empty() || !decodeWaveTables(encoded,waves)) throw std::runtime_error("Invalid ARC wavetable");
        }
        if(arcFile) {
            if(device.type!="arc" || !preset.at("name").is_string() ||
               preset.at("name").get_ref<const std::string&>().empty() ||
               preset.at("name").get_ref<const std::string&>().size()>240)
                throw std::runtime_error("Invalid ARC patch");
        } else if (preset.at("type") != device.type) throw std::runtime_error("Preset belongs to a different device");
        auto& params = preset.at("params");
        if (device.type=="analog") completeClassicAnalog(params);
        const bool legacy=(device.type=="wavetable" && params.size()==10) || (device.type=="sampler" && (params.size()==5 || params.size()==7));
        const bool prefix=(device.type=="arc" && legacyArcSize(params.size())) ||
            (device.type=="saturator" && params.size()==4);
        if (!params.is_object() || (!legacy && !prefix && params.size() != device.params.size()))
            throw std::runtime_error("Preset parameters do not match this device");
        std::map<std::string, float> parsed;
        for (const auto& p : device.params) {
            if (legacy && (p.id=="map" || (params.size()!=7 && p.id.ends_with("Curve")))) {parsed.emplace(p.id,0);continue;}
            if(prefix && size_t(&p-device.params.data())>=params.size()) {
                parsed.emplace(p.id,device.type=="arc" ? arcPresets().front().params.at(p.id) : p.value);
                continue;
            }
            auto it = params.find(p.id);
            if (it == params.end() || !it->is_number() || !valid(p, it->get<double>()))
                throw std::runtime_error("Invalid preset parameter " + p.id);
            parsed.emplace(p.id, it->get<float>());
        }
        if(tables) tables->swap(encoded);
        values.swap(parsed);
        return true;
    } catch (const Json::exception&) {
        error = "Invalid device preset JSON";
    } catch (const std::exception& e) {
        error = e.what();
    }
    return false;
}
} // namespace ghovlz
