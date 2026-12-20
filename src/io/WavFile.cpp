#include "io/WavFile.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <array>
#include <filesystem>
#include <vector>

namespace ghovlz {
namespace {

void write16(std::ostream& o, uint16_t v) {
    char b[2] = {static_cast<char>(v & 255), static_cast<char>((v >> 8) & 255)};
    o.write(b, 2);
}
void write32(std::ostream& o, uint32_t v) {
    char b[4] = {static_cast<char>(v & 255), static_cast<char>((v >> 8) & 255),
                 static_cast<char>((v >> 16) & 255), static_cast<char>((v >> 24) & 255)};
    o.write(b, 4);
}
uint16_t read16(std::istream& in) {
    unsigned char b[2]{};
    in.read(reinterpret_cast<char*>(b), 2);
    return static_cast<uint16_t>(b[0] | (b[1] << 8));
}
uint32_t read32(std::istream& in) {
    unsigned char b[4]{};
    in.read(reinterpret_cast<char*>(b), 4);
    return static_cast<uint32_t>(b[0] | (b[1] << 8) | (b[2] << 16) | (b[3] << 24));
}

} // namespace

bool writeWav24(const std::string& path, const float* interleaved, int channels, int frames, int sampleRate) {
    std::ofstream o(std::filesystem::u8path(path), std::ios::binary);
    if (!writeWav24(o,interleaved,channels,frames,sampleRate)) return false;
    o.close();
    return static_cast<bool>(o);
}

bool writeWav24(std::ostream& o, const float* interleaved, int channels, int frames, int sampleRate) {
    if (!o || !interleaved || channels<1 || channels>2 || frames<=0 ||
        sampleRate<1 || sampleRate>768000 || int64_t(frames)*channels*3>2147483647)
        return false;
    const uint32_t dataBytes = static_cast<uint32_t>(frames * channels * 3);
    o.write("RIFF", 4);
    write32(o, 36 + dataBytes);
    o.write("WAVE", 4);
    o.write("fmt ", 4);
    write32(o, 16);
    write16(o, 1);
    write16(o, static_cast<uint16_t>(channels));
    write32(o, static_cast<uint32_t>(sampleRate));
    write32(o, static_cast<uint32_t>(sampleRate * channels * 3));
    write16(o, static_cast<uint16_t>(channels * 3));
    write16(o, 24);
    o.write("data", 4);
    write32(o, dataBytes);
    const int n = frames * channels;
    std::array<char,3*4096> bytes;
    size_t used=0;
    for (int i = 0; i < n; ++i) {
        float s = std::isfinite(interleaved[i])?std::clamp(interleaved[i],-1.f,1.f):0.f;
        // A loaded 24-bit PCM sample must quantize to its original value.
        int v = std::min(8388607,static_cast<int>(std::lrint(s * 8388608.0)));
        unsigned u = static_cast<unsigned>(v);
        bytes[used++]=static_cast<char>(u & 255);
        bytes[used++]=static_cast<char>((u >> 8) & 255);
        bytes[used++]=static_cast<char>((u >> 16) & 255);
        if(used==bytes.size() || i==n-1) {
            o.write(bytes.data(),std::streamsize(used));
            if(!o) return false;
            used=0;
        }
    }
    return static_cast<bool>(o);
}

bool matchesWav24(const std::string& path,const float* data,int channels,int frames,int rate) {
    // Compare in blocks without another copy of a long recording in memory.
    struct Compare final : std::streambuf {
        std::ifstream file;
        explicit Compare(const std::string& name):file(std::filesystem::u8path(name),std::ios::binary){}
        std::streamsize xsputn(const char* src,std::streamsize n) override {
            std::array<char,3*4096> block;
            if(n<0 || n>std::streamsize(block.size()) || !file.read(block.data(),n)) return 0;
            return std::equal(block.data(),block.data()+n,src)?n:0;
        }
    } compare(path);
    std::ostream out(&compare);
    return writeWav24(out,data,channels,frames,rate) &&
        compare.file.peek()==std::char_traits<char>::eof() && !compare.file.bad();
}

bool readWav(const std::string& path, WavData& out) {
    int frames=0;
    return readWavPrefix(path,out,-1,frames);
}
bool readWavPrefix(const std::string& path,WavData& out,int seconds,int& sourceFrames) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in)
        return false;
    char riff[4];
    in.read(riff, 4);
    if (!in || std::string(riff, 4) != "RIFF")
        return false;
    read32(in);
    char wave[4];
    in.read(wave, 4);
    if (!in || std::string(wave, 4) != "WAVE")
        return false;
    uint16_t format = 1, channels = 2, bits = 16;
    uint32_t rate = 48000;
    uint32_t dataBytes = 0;
    bool haveData = false,haveFormat=false;
    while (in && !haveData) {
        char id[4];
        in.read(id, 4);
        if (!in)
            break;
        const uint32_t size = read32(in);
        const std::string sid(id, 4);
        if (sid == "fmt ") {
            if(size<16 || !in) return false;
            format = read16(in);
            channels = read16(in);
            rate = read32(in);
            read32(in);
            const auto align=read16(in);
            bits = read16(in);
            uint32_t consumed=16;
            if(format==0xfffe) {
                // WAVE_FORMAT_EXTENSIBLE is common for 24-bit PCM exported by
                // FFmpeg and Windows audio tools. Validate the whole subtype
                // GUID rather than treating any matching low word as PCM.
                if(size<40) return false;
                const auto extension=read16(in),validBits=read16(in);
                read32(in); // Channel mask. Retain the original channel order.
                const auto subtype=read32(in);
                constexpr std::array<unsigned char,12> waveGuid{
                    0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
                std::array<unsigned char,12> guid{};
                in.read(reinterpret_cast<char*>(guid.data()),guid.size());
                if(!in || extension<22 || extension>size-18 || validBits>bits ||
                   align!=uint32_t(channels)*(bits/8) || guid!=waveGuid ||
                   (subtype!=1 && subtype!=3)) return false;
                format=static_cast<uint16_t>(subtype);
                consumed=40;
            }
            in.seekg(static_cast<std::streamoff>(size-consumed)+(size&1),std::ios::cur);
            haveFormat=true;
        } else if (sid == "data") {
            dataBytes = size;
            haveData = true;
        } else {
            in.seekg(static_cast<std::streamoff>(size) + (size & 1), std::ios::cur);
        }
    }
    if (!haveData || !haveFormat || channels < 1 || channels > 2 || rate == 0 || rate > 768000 || dataBytes == 0 ||
        dataBytes > 500000000 || !((format == 1 && (bits == 16 || bits == 24 || bits == 32)) || (format == 3 && bits == 32)))
        return false;
    const auto start = in.tellg();
    in.seekg(0,std::ios::end);
    if (!in || in.tellg() - start < dataBytes) return false;
    in.seekg(start);
    const int bytesPer = bits / 8;
    if (bytesPer <= 0 || dataBytes%(bytesPer*channels)!=0)
        return false;
    sourceFrames=static_cast<int>(dataBytes/(bytesPer*channels));
    const int frames=seconds<0?sourceFrames:int(std::min<int64_t>(sourceFrames,int64_t(seconds)*rate));
    out.sampleRate = static_cast<int>(rate);
    out.channels = channels;
    out.interleaved.resize(static_cast<size_t>(frames) * channels);
    for (int i = 0; i < frames * channels; ++i) {
        if (format == 3 && bits == 32) {
            float s = 0;
            in.read(reinterpret_cast<char*>(&s), 4);
            out.interleaved[i] = std::isfinite(s) ? s : 0;
        } else if (bits == 16) {
            const int16_t s = static_cast<int16_t>(read16(in));
            out.interleaved[i] = s / 32768.f;
        } else if (bits == 24) {
            unsigned char b[3]{};
            in.read(reinterpret_cast<char*>(b), 3);
            int v = b[0] | (b[1] << 8) | (b[2] << 16);
            if (v & 0x800000)
                v |= ~0xFFFFFF;
            out.interleaved[i] = v / 8388608.f;
        } else if (bits == 32 && format == 1) {
            const uint32_t u = read32(in);
            out.interleaved[i] = static_cast<int32_t>(u) / 2147483648.f;
        } else {
            return false;
        }
    }
    return bool(in);
}

} // namespace ghovlz
