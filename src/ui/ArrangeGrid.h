#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace ghovlz {
// Quarter-note time. A viewport scroll never changes the lattice or its phase.
struct ArrangeGrid {
    static constexpr int off=5, automatic=6, locked=7;
    static constexpr double finest=1./64., minimumSpan=.25;
    double beat,bar,pixels,base;
    bool triplet,enabled,adaptive;
    double unit() const {return base*(triplet?2./3.:1.);}
    double step() const {return enabled?unit():0.;}
    static double choose(double beat,int beats,double pixels,int density) {
        if(pixels<=0)return 1.;
        const double minimum=std::ldexp(18.,-density)/pixels;
        // Coarsen to whole measures rather than let a half-bar straddle
        // the downbeat in 3/4, 5/4 or 7/8.
        double u=beat*beats;
        if(minimum>u) {
            while(u<minimum && u<beat*beats*1024)u*=2;
        } else {
            int group=1;
            while(group*beat<minimum && group*2<=beats && beats%(group*2)==0)group*=2;
            if(group*beat>=minimum) {
                u=group*beat;
                while(u*.5>=minimum && u*.5>=finest)u*=.5;
            }
        }
        return std::max(u,finest);
    }
    std::string label() const {
        if(!enabled)return "Off";
        std::string name;
        if(base>=bar && std::abs(std::remainder(base,bar))<1.e-7) {
            int n=int(std::round(base/bar));
            name=std::to_string(n)+(n==1?" bar":" bars");
        } else {
            // A frozen 3/4 bar halved is 3/8, for example.
            int n=int(std::round(base*64.)),d=256;
            while(d>1 && n%2==0){n/=2;d/=2;}
            name=std::to_string(n)+"/"+std::to_string(d);
        }
        return triplet?name+"T":name;
    }
    enum Rank { Minor, Division, Beat, Bar };
    static bool multiple(double q,double u) {return std::abs(std::remainder(q,u))<1.e-7;}
    // Even a locked 1/256 grid spanning hours costs only O(view width).
    // Always multiply the absolute tick index, including for fractionally
    // scrolled triplets. Never restart the pattern at the viewport edge.
    template<class F> void ticks(double first,double last,F emit) const {
        if(pixels<=0 || last<=first)return;
        double stride=unit();
        if(stride*pixels<5. && triplet)stride*=3;
        while(stride*pixels<5.)stride*=2;
        const auto start=std::int64_t(std::ceil(first/stride-1.e-8));
        const auto end=std::int64_t(std::ceil(last/stride-1.e-8));
        for(auto i=start;i<end;++i) {
            double q=i*stride;
            auto rank=multiple(q,bar)?Bar:multiple(q,beat)?Beat:
                      (i%(triplet?3:4)==0?Division:Minor);
            emit(q,rank);
        }
    }
};
}
