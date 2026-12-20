#include "ui/AutomationTake.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <limits>

using namespace ghovlz;
namespace {
float sample(const Lane& lane, double q, bool discrete = false) {
    auto b = std::upper_bound(lane.points.begin(), lane.points.end(), q,
                              [](double x, const AutoPoint& p) { return x < p.quarter; });
    if (b == lane.points.begin()) return b->value;
    auto a = b - 1;
    if (b == lane.points.end() || discrete) return a->value;
    return a->value + (b->value - a->value) *
        automationShape(float((q - a->quarter) / (b->quarter - a->quarter)), a->curve);
}
void checkPoints(const Lane& lane) {
    REQUIRE_FALSE(lane.points.empty());
    for (size_t i = 1; i < lane.points.size(); ++i)
        CHECK(lane.points[i-1].quarter < lane.points[i].quarter);
}
}

TEST_CASE("Touch preserves both sides of bent automation and holds until release", "[take]") {
    for (const float curve : {-1.f, .8f}) {
        const Lane source{"gain", {{0,-20,curve},{10,5}}};
        std::vector<Lane> lanes{source, {"pan", {{2,1}}, false}};
        AutomationTake take;
        take.begin(2,0,16,false);
        take.write("gain",2,-5,false);
        take.write("gain",3,10,false);
        take.write("gain",3,0,false);
        REQUIRE(take.commit(lanes,5));
        REQUIRE_FALSE(take.commit(lanes,6));
        checkPoints(lanes[0]);
        for (double q : {.1,1.,1.999,5.001,7.,9.8})
            CHECK(sample(lanes[0],q) == Catch::Approx(sample(source,q)).margin(.0001));
        CHECK(sample(lanes[0],2.5) == Catch::Approx(-2.5));
        CHECK(sample(lanes[0],5) == 0);
        REQUIRE(lanes[1].points.size() == 1);
        CHECK_FALSE(lanes[1].enabled);
    }
}

TEST_CASE("Clip punches inherit a cropped parent and interpolate crossings", "[take]") {
    Lane parent{"cutoff", {{0,10,-.65f},{12,90}}};
    AutomationTake take;
    std::vector<Lane> lanes;
    take.begin(7,0,16,false);
    take.setBase("cutoff",0);
    take.setParent("cutoff",parent);
    take.write("cutoff",7,57,false);
    REQUIRE(take.commit(lanes,8,6,4));
    checkPoints(lanes.front());
    CHECK(lanes[0].points.front().quarter == 0);
    CHECK(lanes[0].points.back().quarter == 4);
    for (double q : {0.,.5,2.5,4.})
        CHECK(sample(lanes[0],q) == Catch::Approx(sample(parent,q+6)).margin(.0001));
    CHECK(sample(lanes[0],1.5) == 57);
    take.begin(5,0,16,false);
    take.write("cutoff",5,10,false);
    take.write("cutoff",11,70,false);
    REQUIRE(take.commit(lanes,11,6,4));
    REQUIRE(lanes[0].points.size() == 2);
    CHECK(sample(lanes[0],0) == Catch::Approx(20));
    CHECK(sample(lanes[0],4) == Catch::Approx(60));
    take.begin(1,0,16,false);
    take.write("other",1,5,false);
    REQUIRE_FALSE(take.commit(lanes,2,6,4));
    CHECK(lanes.size() == 1);
}

TEST_CASE("Loop wrap and backward seek leave untouched intervals alone", "[take]") {
    std::vector<Lane> lanes;
    AutomationTake take;
    take.begin(7,4,8,true);
    take.setBase("a",0);
    take.setBase("b",2);
    take.write("a",7,4,false);
    take.write("b",7,7,false);
    take.write("a",4.5,5,false);
    REQUIRE(take.commit(lanes,5));
    REQUIRE(lanes.size() == 2);
    for (const auto& lane : lanes) checkPoints(lane);
    CHECK(sample(lanes[0],7.75) == 4);
    CHECK(sample(lanes[0],4.75) == 5);
    CHECK(sample(lanes[0],6) == 0);
    CHECK(sample(lanes[1],4.75) == 7);
    CHECK(sample(lanes[1],6) == 2);
    take.begin(10,0,0,false);
    take.write("a",10,30,false);
    take.write("a",1,8,false);
    REQUIRE(take.commit(lanes,2));
    CHECK(sample(lanes[0],1.5) == 8);
    CHECK(sample(lanes[0],6) == 0);
    CHECK(sample(lanes[0],10) == 30);
}

TEST_CASE("Discrete taps return to base and respect the next event and loop", "[take]") {
    AutomationTake take;
    std::vector<Lane> lanes;
    auto tap = [&](double q) {
        take.begin(q,0,4,true);
        take.setBase("bypass",0);
        take.write("bypass",q,1,true);
        REQUIRE(take.commit(lanes,q));
        checkPoints(lanes.front());
    };
    tap(1);
    CHECK(sample(lanes[0],.99,true) == 0);
    CHECK(sample(lanes[0],1.24,true) == 1);
    CHECK(sample(lanes[0],1.26,true) == 0);
    lanes[0].points.push_back({2.1,0});
    tap(2);
    CHECK(sample(lanes[0],2.09,true) == 1);
    CHECK(sample(lanes[0],2.1,true) == 0);
    tap(3.9);
    CHECK(sample(lanes[0],3.99,true) == 1);
    CHECK(sample(lanes[0],4.01,true) == 0);
    take.begin(0,0,0,false);
    take.write("a",0,std::numeric_limits<float>::infinity(),false);
    REQUIRE_FALSE(take.commit(lanes,2));
    CHECK(lanes.size() == 1);
}
