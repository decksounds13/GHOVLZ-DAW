#include "audio/AsioFormat.h"
#include <catch2/catch_test_macros.hpp>
#include <array>
#include <climits>

namespace asio = ghovlz::asio;

TEST_CASE("ASIO type IDs distinguish PCM from DSD and unsupported formats","[audio][asio]") {
    for (int i = -1; i <= 64; ++i) {
        CAPTURE(i);
        const bool valid = (i >= 0 && i <= 4) || (i >= 8 && i <= 11) ||
                           (i >= 16 && i <= 20) || (i >= 24 && i <= 27);
        CHECK(asio::supported(i) == valid);
    }
    unsigned char guard = 0xAA;
    asio::write(&guard, 32, 0, .8f);
    asio::write(&guard, 19, -1, .8f);
    asio::write(nullptr, 16, 0, 1.f);
    CHECK(guard == 0xAA);
    CHECK(asio::read(&guard, 32, 0) == 0);
    CHECK(asio::read(&guard, 16, -1) == 0);
    CHECK(asio::read(nullptr, 19, 0) == 0);
}

TEST_CASE("ASIO sample widths, sign extension and byte order match independent fixtures","[audio][asio]") {
    struct Format {
        int kind, bytes;
        std::uint64_t minusHalf;
    };
    constexpr Format formats[] = {
        {0,2,0xC000}, {1,3,0xC00000}, {2,4,0xC0000000},
        {3,4,0xBF000000}, {4,8,0xBFE0000000000000ULL},
        {8,4,0xFFFFC000}, {9,4,0xFFFF0000}, {10,4,0xFFFC0000}, {11,4,0xFFC00000}
    };
    for (const auto& format : formats) for (int bank : {0,16}) {
        const int type = format.kind + bank;
        CAPTURE(type);
        std::array<unsigned char, 26> bytes{};
        bytes.fill(0xA5);
        auto expected = bytes;
        for (int k = 0; k < format.bytes; ++k) {
            const int index = bank ? k : format.bytes-k-1;
            expected[1+format.bytes+index] = static_cast<unsigned char>(format.minusHalf >> (k*8));
        }
        CHECK(asio::read(expected.data()+1,type,1) == -.5f);
        asio::write(bytes.data()+1,type,1,-.5f);
        CHECK(bytes == expected);
        for (float input : {-2.f,-1.f,-.85f,-.2f,0.f,.13f,.9f,1.f,2.f}) {
            CAPTURE(input);
            asio::write(bytes.data()+1,type,1,input);
            const float output = asio::read(bytes.data()+1,type,1);
            CHECK(std::abs(output - std::clamp(input,-1.f,1.f)) <= 1.f/32768);
        }
        for (float value : {std::numeric_limits<float>::infinity(),
                            std::numeric_limits<float>::quiet_NaN()}) {
            asio::write(bytes.data()+1,type,1,value);
            CHECK(asio::read(bytes.data()+1,type,1) == 0.f);
        }
    }
}

TEST_CASE("ASIO rejects non-finite driver samples and saturates positive integer full scale","[audio][asio]") {
    unsigned char bytes[8] {};
    std::fill_n(bytes,8,0xff);
    for (int type : {3,4,19,20}) CHECK(asio::read(bytes,type,0) == 0.f);
    asio::write(bytes,18,0,1.f);
    CHECK(bytes[3] == 0x7f);
    CHECK(bytes[2] == 0xff);
    CHECK(bytes[1] == 0xff);
    CHECK(bytes[0] == 0xff);
    // Read the sign at bit 23 even when a driver leaves the high byte clear.
    bytes[3] = 0;
    CHECK(asio::read(bytes,27,0) == -1.f/8388608);
}

TEST_CASE("ASIO block requests follow fixed, power and linear driver ranges","[audio][asio]") {
    CHECK(asio::chooseFrames(64,256,256,256,0) == 256);
    CHECK(asio::chooseFrames(128,32,512,96,0) == 96);
    CHECK(asio::chooseFrames(0,32,1024,128,-1) == 128);
    CHECK(asio::chooseFrames(24,32,1024,128,-1) == 32);
    CHECK(asio::chooseFrames(96,32,1024,128,-1) == 64);
    CHECK(asio::chooseFrames(97,32,1024,128,-1) == 128);
    CHECK(asio::chooseFrames(480,48,768,192,-1) == 384);
    CHECK(asio::chooseFrames(104,48,192,80,32) == 112);
    CHECK(asio::chooseFrames(220,48,192,80,32) == 176);
    CHECK(asio::chooseFrames(INT_MAX,32,INT_MAX,128,-1) == (1<<30));
    CHECK(asio::chooseFrames(INT_MAX,32,INT_MAX,32,INT_MAX) == 32);
    CHECK(asio::chooseFrames(128,0,1024,128,-1) == 0);
    CHECK(asio::chooseFrames(128,256,64,128,1) == 0);
    CHECK(asio::chooseFrames(128,64,256,512,1) == 0);
    CHECK(asio::chooseFrames(128,64,256,128,-2) == 0);
}
