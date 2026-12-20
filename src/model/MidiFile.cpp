#include "model/MidiFile.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <tuple>

namespace ghovlz {
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
constexpr uint32_t ppq = 960;
constexpr uint32_t maxTick = 0x0fffffff; // SMF deltas have at most four bytes.
constexpr size_t maxNotes = 1'000'000;

void bigEndian(Bytes& out, uint32_t value, int count) {
    while (count > 0) out.push_back(uint8_t(value >> (8 * --count)));
}

void variableLength(Bytes& out, uint32_t value) {
    for (int shift = 21; shift > 0; shift -= 7)
        if (value >> shift) out.push_back(uint8_t(0x80 | ((value >> shift) & 0x7f)));
    out.push_back(uint8_t(value & 0x7f));
}

void appendTrack(Bytes& file, Bytes& data,uint32_t tail=0) {
    variableLength(data,tail);
    data.insert(data.end(), {0xff, 0x2f, 0});
    file.insert(file.end(), {'M','T','r','k'});
    bigEndian(file, uint32_t(data.size()), 4);
    file.insert(file.end(), data.begin(), data.end());
}

bool encodePart(Bytes& file, const MidiPart& part,uint32_t endTick) {
    struct Gate { uint32_t on, off; int pitch, velocity; };
    std::vector<Gate> gates;
    gates.reserve(part.notes.size());
    for (const auto& n : part.notes) {
        const double end = (n.startQ + n.lengthQ) * ppq;
        if (!(n.startQ >= 0 && n.lengthQ > 0 && end <= maxTick) ||
            !(n.velocity >= 0 && n.velocity <= 1) || n.pitch < 0 || n.pitch > 127) return false;
        const auto on = uint32_t(std::round(n.startQ * ppq));
        if (on >= maxTick) return false;
        gates.push_back({on, std::max(on + 1, uint32_t(std::round(end))), n.pitch,
                         std::max(1, int(std::round(n.velocity * 127)))});
    }
    std::sort(gates.begin(), gates.end(), [](const Gate& a, const Gate& b) {
        return std::tie(a.pitch, a.on) < std::tie(b.pitch, b.on);
    });

    // A MIDI note-off cannot identify which instance of a key to release.
    // Merge coincident hits and close an overlapping gate before its retrigger.
    struct Event { uint32_t tick; int status, pitch, velocity; };
    std::vector<Event> events;
    events.reserve(gates.size() * 2);
    for (size_t i = 0; i < gates.size();) {
        Gate g = gates[i++];
        while (i < gates.size() && gates[i].pitch == g.pitch && gates[i].on == g.on) {
            g.off = std::max(g.off, gates[i].off);
            g.velocity = std::max(g.velocity, gates[i++].velocity);
        }
        if (i < gates.size() && gates[i].pitch == g.pitch) g.off = std::min(g.off, gates[i].on);
        events.push_back({g.on, 0x90 | part.channel, g.pitch, g.velocity});
        events.push_back({g.off, 0x80 | part.channel, g.pitch, 0});
    }
    std::sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
        return std::tie(a.tick, a.status, a.pitch) < std::tie(b.tick, b.status, b.pitch);
    });
    Bytes track{0, 0xff, 0x03};
    variableLength(track, uint32_t(part.name.size()));
    track.insert(track.end(), part.name.begin(), part.name.end());
    uint32_t previous = 0;
    for (const auto& e : events) {
        variableLength(track, e.tick - previous);
        track.insert(track.end(), {uint8_t(e.status), uint8_t(e.pitch), uint8_t(e.velocity)});
        previous = e.tick;
    }
    appendTrack(file, track,endTick>previous?endTick-previous:0);
    return true;
}

bool saveBytes(const fs::path& path, const Bytes& bytes) {
    const auto status = fs::symlink_status(path);
    if (fs::exists(status) && !fs::is_regular_file(status)) return false;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = path.parent_path() / (".ghovlz-midi-" + std::to_string(stamp));
    const auto temp = dir / "mix.mid";
    if (!fs::create_directory(dir)) return false;
    struct Cleanup {
        const fs::path& file;
        const fs::path& dir;
        ~Cleanup() {
            std::error_code ec;
            fs::remove(file, ec);
            fs::remove(dir, ec);
        }
    } cleanup{temp, dir};
    std::ofstream stream(temp, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    stream.close();
    if (!stream) return false;
    fs::rename(temp, path);
    return true;
}
} // namespace

bool writeMidiFile(const std::string& utf8Path, double bpm,
                   const std::vector<MidiPart>& parts, std::string& error,
                   double lengthQ,int numerator,int denominator) try {
    error.clear();
    if (utf8Path.empty() || utf8Path.find('\0') != std::string::npos) {
        error = "Choose a MIDI file name";
        return false;
    }
    if (!(bpm >= 60'000'000.0 / 0xffffff && bpm <= 60'000'000.0)) {
        error = "Tempo outside MIDI range";
        return false;
    }
    if (parts.empty() || parts.size() > 256) {
        error = "Choose between 1 and 256 MIDI parts";
        return false;
    }
    Bytes file{'M','T','h','d', 0,0,0,6, 0,1};
    bigEndian(file, uint32_t(parts.size() + 1), 2);
    bigEndian(file, ppq, 2);
    Bytes tempo{0, 0xff, 0x51, 3};
    bigEndian(tempo, uint32_t(std::round(60'000'000.0 / bpm)), 3);
    if(!(lengthQ>=0 && lengthQ*ppq<=maxTick) || numerator<0 || numerator>255 ||
       denominator<=0 || denominator>128 || (denominator&(denominator-1))) {
        error="Invalid MIDI length or meter";return false;
    }
    const auto endTick=uint32_t(std::round(lengthQ*ppq));
    if(numerator) {
        uint8_t power=0;
        for(int n=denominator;n>1;n/=2) ++power;
        tempo.insert(tempo.end(),{0,0xff,0x58,4,uint8_t(numerator),power,24,8});
    }
    appendTrack(file, tempo,endTick);
    size_t total = 0;
    for (const auto& part : parts) {
        if (part.channel < 0 || part.channel > 15 || part.name.size() > 4096 ||
            part.notes.size() > maxNotes - total || !encodePart(file, part,endTick)) {
            error = "Invalid MIDI part or too many notes";
            return false;
        }
        total += part.notes.size();
    }
    if (!total) {
        error = "No MIDI notes to export";
        return false;
    }
    if (!saveBytes(std::u8string(utf8Path.begin(), utf8Path.end()), file)) {
        error = "Could not save MIDI file. Check the folder and free space.";
        return false;
    }
    return true;
} catch (const std::exception&) {
    error = "Cannot write MIDI file. Check the destination and available space.";
    return false;
}
} // namespace ghovlz
