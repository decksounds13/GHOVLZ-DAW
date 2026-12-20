#include "model/MidiRead.h"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <span>

namespace ghovlz {
namespace {
namespace fs=std::filesystem;
constexpr size_t maxBytes=24*1024*1024, maxParts=256, maxNotes=1'000'000;
constexpr uint32_t maxQuarters=65536;
struct Invalid { const char* reason; };
void insist(bool ok,const char* why="Malformed or incomplete MIDI file.") {
    if(!ok) throw Invalid{why};
}

struct Cursor {
    std::span<const uint8_t> bytes;
    std::span<const uint8_t> take(size_t count) {
        insist(count<=bytes.size());
        auto head=bytes.first(count);
        bytes=bytes.subspan(count);
        return head;
    }
    uint8_t byte() {return take(1)[0];}
    uint32_t number(size_t width) {
        uint32_t x=0;
        for(auto b:take(width)) x=x*256+b;
        return x;
    }
    uint32_t variable() {
        uint32_t n=0;
        for(int i=0;i<4;++i) {
            auto b=byte();
            n=(n<<7)|(b&127);
            if(!(b&128)) return n;
        }
        throw Invalid{"Invalid MIDI variable length."};
    }
};

// Preserve UTF-8 names. Some older sequencers use raw eight-bit text.
// Replace invalid bytes so a later project JSON save cannot fail.
std::string trackName(std::span<const uint8_t> data) {
    std::string name;
    data=data.first(std::min<size_t>(data.size(),4096));
    while(!data.empty()) {
        const uint8_t first=data[0];
        size_t n=first<128?1:first<194?0:first<224?2:first<240?3:first<=244?4:0;
        if(n>data.size()) n=0;
        for(size_t i=1;i<n;++i) if((data[i]&192)!=128) n=0;
        if(n>=3 && ((first==224 && data[1]<160) || (first==237 && data[1]>=160) ||
                    (first==240 && data[1]<144) || (first==244 && data[1]>=144))) n=0;
        if(!n) {name+='?';n=1;}
        else if(first<32 || first==127) name+=' ';
        else name.append(reinterpret_cast<const char*>(data.data()),n);
        data=data.subspan(n);
    }
    if(name.find_first_not_of(' ')==std::string::npos) name.clear();
    return name;
}

struct Parser {
    MidiFileData result;
    uint32_t ppq=0;
    size_t events=0,onsets=0;

    void track(Cursor stream) {
        // Positions and lengths stay in exact ticks until this track ends.
        std::array<std::vector<Note>,16> notes;
        std::array<std::array<int,128>,16> active{};
        uint8_t running=0;
        uint32_t tick=0;
        std::string name;
        for(;;) {
            insist(++events<=3'000'000,"Too many MIDI events.");
            const auto wait=stream.variable();
            insist(wait<=ppq*maxQuarters-tick,"MIDI clip exceeds 65536 quarter notes.");
            tick+=wait;
            const auto first=stream.byte();
            if(first==0xff || first==0xf0 || first==0xf7) {
                running=0;
                if(first!=0xff) {
                    stream.take(stream.variable()); // Skip system exclusive data.
                    continue;
                }
                const auto kind=stream.byte();
                insist(kind<128);
                auto payload=stream.take(stream.variable());
                if(kind==0x2f) {
                    insist(payload.empty() && stream.bytes.empty(),"Invalid MIDI end of track.");
                    break;
                }
                if(kind==3 && name.empty()) name=trackName(payload);
                continue;
            }
            if(first>=128) {
                insist(first<0xf0,"Unsupported MIDI system event.");
                running=first;
            }
            insist(running>=128,"Missing MIDI running status.");
            const int channel=running&15, code=running>>4;
            const int key=first<128?first:stream.byte();
            const int value=(code==12 || code==13)?0:stream.byte();
            insist(key<128 && value<128,"Invalid MIDI data byte.");
            if(code!=8 && code!=9) continue;
            auto& list=notes[channel];
            auto& index=active[channel][key]; // one-based index, zero when idle
            const bool on=code==9 && value>0;
            if(on) insist(++onsets<=maxNotes,"Too many MIDI notes.");
            if(index) {
                auto& prev=list[index-1];
                if(on && prev.startQ==tick) {
                    prev.velocity=std::max(prev.velocity,value/127.f);
                    continue;
                }
                // A retrigger ends a previous gate on this key.
                prev.lengthQ=tick-prev.startQ;
                index=0;
            }
            if(on) {
                list.push_back({double(tick),0,key,value/127.f});
                index=int(list.size());
            }
        }
        result.lengthQ=std::max(result.lengthQ,tick/double(ppq));
        for(int channel=0;channel<16;++channel) {
            auto& list=notes[channel];
            if(list.empty()) continue;
            for(auto index:active[channel]) if(index) {
                auto& n=list[index-1];
                n.lengthQ=tick-n.startQ; // explicit EOT closes a sustained note
            }
            std::erase_if(list,[](const Note& n){return n.lengthQ<=0;});
            if(list.empty()) continue;
            insist(result.parts.size()<maxParts,"Too many MIDI channels or tracks.");
            for(auto& n:list) {n.startQ/=ppq;n.lengthQ/=ppq;}
            result.parts.push_back({name.empty()?"MIDI "+std::to_string(result.parts.size()+1):name,
                                    channel,std::move(list)});
        }
    }

    MidiFileData parse(Cursor file) {
        insist(file.number(4)==0x4d546864,"Missing MIDI file header.");
        Cursor header{file.take(file.number(4))};
        const auto format=header.number(2), tracks=header.number(2);
        ppq=header.number(2);
        insist(format<=1,"Only MIDI formats 0 and 1 are supported.");
        insist(tracks>=1 && tracks<=maxParts+1 && (format==1 || tracks==1),"Invalid MIDI track count.");
        insist(ppq && !(ppq&0x8000),"Only MIDI with a PPQ timebase is supported.");
        for(uint32_t i=0;i<tracks;++i) {
            insist(file.number(4)==0x4d54726b,"Missing MIDI track header.");
            track({file.take(file.number(4))});
        }
        insist(file.bytes.empty(),"Unexpected data after MIDI tracks.");
        insist(!result.parts.empty(),"No playable notes in this MIDI file.");
        return std::move(result);
    }
};
} // namespace

bool readMidiFile(const std::string& utf8Path,MidiFileData& out,std::string& error) try {
    error.clear();
    insist(!utf8Path.empty() && utf8Path.size()<=32768 && utf8Path.find('\0')==std::string::npos,
           "Invalid MIDI file path.");
    fs::path path(std::u8string(utf8Path.begin(),utf8Path.end()));
    insist(fs::is_regular_file(path),"Choose a MIDI file.");
    const auto length=fs::file_size(path);
    insist(length>=14 && length<=maxBytes,"MIDI file is empty, truncated or larger than 24 MiB.");
    std::vector<uint8_t> data(static_cast<size_t>(length));
    std::ifstream in(path,std::ios::binary);
    insist(bool(in.read(reinterpret_cast<char*>(data.data()),std::streamsize(data.size()))) &&
           in.peek()==std::char_traits<char>::eof() && !in.bad(),"Could not read complete MIDI file.");
    out=Parser{}.parse({data});
    return true;
} catch(const Invalid& bad) {
    error=bad.reason;
    return false;
} catch(const std::exception&) {
    error="Cannot read MIDI file. Check the file and available memory.";
    return false;
}
} // namespace ghovlz
