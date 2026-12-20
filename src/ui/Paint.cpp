#include "ui/Paint.h"
#include "ui/StudioPrompt.h"
#include "ui/Automation.h"
#include "ui/ArcEditor.h"
#include "ui/EffectGraph.h"
#include "ui/DisplayGlass.h"
#include "ui/Meter.h"
#include "ui/ScopeAnalysis.h"
#include "ui/ScopeTiles.h"
#include "dsp/Devices.h"
#include "dsp/Tuner.h"
#include "dsp/LayerRack.h"
#include "dsp/DelayTime.h"
#include "dsp/Presets.h"
#include "dsp/Arc.h"
#include "dsp/Chains.h"
#include "host/PluginCatalog.h"
#include "ui/Envelope.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace ghovlz {
void drawZoomLens(Canvas& c,float x,float y,float radius,Color ink,float weight){
    c.arc(x,y,radius,0,6.28318f,ink,weight);
    c.line(x+radius*.71f,y+radius*.71f,x+radius*1.72f,y+radius*1.72f,ink,weight*1.35f);
    c.line(x-radius*.52f,y,x+radius*.52f,y,ink,weight*.76f);
    c.line(x,y-radius*.52f,x,y+radius*.52f,ink,weight*.76f);
}
void paintDriveControls(Canvas&,Studio&,Rect,Device&,int row,int slot,Color tint);
namespace {
using A = Action;
using S = std::string;
Color rgb(unsigned v) { return Color::argb(v | 0xff000000); }
const auto background=rgb(0x101114), desk=rgb(0x191b20), raised=rgb(0x25282f),
           edge=rgb(0x353841), text=rgb(0xeff0f2), low=rgb(0xaeb3be), muted=rgb(0x878d9b),
           gold=rgb(0xf8bb61), mint=rgb(0x62dbac), coral=rgb(0xff6a76), black=rgb(0x0b0d10),
           lilac=rgb(0xc5a1ff);
Color color(int i) {
    static const unsigned palette[]={0xf3aa60,0xf48067,0xe987a3,0xaa91ed,0x65c5ee,0x65d4be,0xb5d476,0xe3bc70,0x819bcc,0xc48cc4};
    return rgb(palette[std::max(0,i)%10]);
}
S num(double x,int decimals=0) {
    char b[48]; std::snprintf(b,sizeof b,"%.*f",decimals,x); return b;
}
S position(double q,const Project& p) {
    double beats=std::max(0.,q)*p.denominator/4;
    const int n=std::max(1,p.numerator);
    char b[60]; std::snprintf(b,sizeof b,"%03d . %d . %02d",int(beats)/n+1,int(beats)%n+1,int(beats*4)%4+1);
    return b;
}
S val(float v) {
    if (std::abs(v)>=1000) return num(v/1000,2)+"k";
    return num(v, std::abs(v)>=100 || float(int(v))==v ? 0 : std::abs(v)>=10 ? 1 : 2);
}

struct MidiName {S track,device,control;};
MidiName midiName(Studio& s,const S& id) {
    for (int row=0;row<=int(s.p.tracks.size());++row) {
        const auto* t=s.track(row);
        if (!t) continue;
        const S prefix="track:"+t->id+":";
        if (id.starts_with(prefix))
            return {t->name,"Channel",id==prefix+"gain"?"Volume":"Pan"};
        for (int n=0;n<int(t->devices.size());++n) {
            const auto& ds=t->devices[n];
            const S base="device:"+ds.id+":";
            if (!id.starts_with(base)) continue;
            const auto key=id.substr(base.size());
            const auto* device=s.e.device(ds.id);
            const auto* control=device?device->find(key):nullptr;
            S name=key=="@input"?"Input trim":key=="@output"?"Output trim":key=="@bypass"?"Bypass":
                   control && !control->name.empty()?control->name:key;
            // Distinguish repeated envelope, oscillator and EQ band labels.
            if (control && (ds.type=="arc" || ds.type=="eq" || ds.type=="dyn") && key!=name)
                name+="  /  "+key;
            return {t->name,num(n+1)+"  "+(ds.type=="arc"?"ARC":ds.name),name};
        }
    }
    return {"Unavailable","",id};
}
} // namespace

// Both the main window and ARC use the same hit targets for learning and repainting.
void paintMidiLearn(Canvas& c,Studio& s,Rect status) {
    const S hovered=s.controlId(s.hit(s.mx,s.my));
    const bool waiting=!s.learnTarget.empty();
    S message;
    for (const auto& hit:s.targets) {
        const S id=s.controlId(hit);
        if (id.empty()) continue;
        const Rect r=hit.box;
        const bool armed=id==s.learnTarget,hot=id==hovered;
        const auto bound=std::find_if(s.p.midiBindings.begin(),s.p.midiBindings.end(),
                                     [&](const auto& m){return m.id==id;});
        const bool mapped=bound!=s.p.midiBindings.end();
        const auto col=armed?gold:mapped?mint:lilac;
        if (hot && !waiting) {
            const auto path=midiName(s,id);
            message=path.track+"  /  "+path.control+"     ";
            if (mapped) message+="Ch "+num(bound->channel+1)+"  CC "+num(bound->cc)+"    Double-click to remove";
            else message+="Click, then move a MIDI control";
        }
        if (r.w<5 || r.h<5) continue;
        c.fillRoundRect(r,3,col.withAlpha(hot || armed?50:mapped?22:12));
        c.strokeRect({r.x+1,r.y+1,r.w-2,r.h-2},col.withAlpha(hot || armed?245:mapped?164:65),armed?2.f:1.f);
        if (!armed && !mapped) continue;
        const S badge=armed?"MOVE":"CC "+num(bound->cc);
        const float width=c.textWidth(badge,11,true)+9;
        if (width+4<=r.w && r.h>=54) {
            const float x=r.x+(r.w-width)*.5f,y=r.y+(r.h-16)*.5f;
            c.fillRoundRect({x,y,width,16},4,col);
            c.drawText(badge,x+4.5f,y+1,11,black,true);
        } else if (r.w>=12 && r.h>=12) {
            c.fillEllipse(r.x+r.w-5,r.y+5,4,4,black);
            c.fillEllipse(r.x+r.w-5,r.y+5,3,3,col);
        }
    }
    if (waiting) {
        const auto path=midiName(s,s.learnTarget);
        message="Move a MIDI control    /    "+path.track+"    /    "+path.device+"    /    "+path.control;
    } else if (message.empty()) {
        message=s.midiStatus.empty()?"Click a highlighted control, then turn a MIDI knob. Right-click to remove a mapping.":s.midiStatus;
    }
    c.fillRect(status,rgb(0x211d2b));
    const Color accent=waiting?gold:lilac;
    const S caption=waiting?"WAITING":"MIDI LEARN";
    const float y=status.y+(status.h-14)*.5f-1;
    c.fillEllipse(status.x+11,status.y+status.h*.5f,3,3,accent);
    c.drawText(caption,status.x+21,y,14,accent,true);
    const float offset=c.textWidth(caption,14,true)+36;
    if (c.textWidth(message,14,false)>status.w-offset-8) {
        while (!message.empty() && c.textWidth(message+"...",14,false)>status.w-offset-8) {
            auto pos=message.size()-1;
            while (pos && (message[pos]&192)==128) --pos;
            message.resize(pos);
        }
        message+="...";
    }
    c.drawText(message,status.x+offset,y,14,text,false);
}

namespace {

struct Desk {
    Canvas& c;
    const Frame& f;
    Studio& s;
    Engine& e;
    Project& p;
    float w,h,side,head,foot,deck;
    bool narrow;
    explicit Desk(Canvas& canvas,const Frame& frame,bool meterWindow=false) :
        c(canvas), f(frame), s(*f.studio), e(s.e), p(s.p), w(float(c.width())), h(float(c.height())),
        side(0), head(96+s.scope.extent(h)+s.overviewHeight(h)), foot(h-28), deck(foot), narrow(w<1190) {
        if(meterWindow) return;
        s.maxBrowser=std::min(540.f,w-720);
        if(s.showLibrary) side=std::clamp(s.browserWidth,178.f,s.maxBrowser);
        s.maxHeader=std::min(420.f,w-side-518);
        s.minPanel=s.panel==4?204.f:s.panel==3?218.f:s.panel==2?202.f:158.f;
        s.maxPanel=std::max(s.minPanel,foot-head-80-8-(s.automationOpen?(s.automationPins.size()>1?189.f:125.f):106.f));
        const float automatic=s.panel==4?std::clamp(h*.30f,225.f,312.f):s.panel==3?h*.37f:s.panel==2?h*.29f:h>=820?194.f:158.f;
        if(s.panel) deck-=std::clamp(s.panelHeights[s.panel]>0?s.panelHeights[s.panel]:automatic,s.minPanel,s.maxPanel);
    }
    void box(Rect r, Color col,float round=0) {
        if (r.w<=0 || r.h<=0) return;
        if (round) c.fillRoundRect(r,round,col); else c.fillRect(r,col);
    }
    void label(S title,float x,float y,float size=15,Color col=text,bool bold=false,float limit=0) {
        if (limit>0 && c.textWidth(title,size,bold)>limit) {
            while (!title.empty() && c.textWidth(title+"...",size,bold)>limit) {
                auto pos=title.size()-1;
                while (pos && (title[pos]&192)==128) --pos;
                title.resize(pos);
            }
            title+="...";
        }
        c.drawText(title,x,y,size,col,bold);
    }
    void center(S title,Rect r,float size=15,Color col=text,bool bold=true) {
        float tw=c.textWidth(title,size,bold);
        label(title,r.x+std::max(3.f,(r.w-tw)*.5f),r.y+(r.h-size)*.5f-1,size,col,bold,std::max(1.f,r.w-5));
    }
    void zone(Rect r,A a,int i=-1,int j=-1,int k=-1,S hint={}) {
        if (a!=A::None && r.w>0 && r.h>0) s.targets.push_back({r,a,i,j,k,std::move(hint)});
    }
    void btn(Rect r,S title,A a,int i=-1,bool on=false,Color tint=gold,S help={},int j=-1,int k=-1,float size=15) {
        bool hover=r.contains(s.mx,s.my);
        if(on && (a==A::Play || a==A::Record)) {
            box({r.x-4,r.y-4,r.w+8,r.h+8},tint.withAlpha(16),8);
            box({r.x-2,r.y-2,r.w+4,r.h+4},tint.withAlpha(34),6);
        }
        const bool raisedFace=r.h>=18 && r.w>=15;
        if(raisedFace) {
            if(on && (a==A::Mute || a==A::Solo || a==A::Arm || a==A::GuitarSound))
                box({r.x-1.5f,r.y-1.5f,r.w+3,r.h+3},tint.withAlpha(34),5);
            box({r.x,r.y+1.5f,r.w,r.h},Color{0,0,0,92},4);
        }
        box(r,on?tint:hover?rgb(0x414550):raised,4);
        if(raisedFace) {
            c.glass(r,4,on?.82f:hover?1.f:.77f);
            box({r.x+3,r.y,r.w-6,1},whiteGlass(on?104:hover?67:34));
            box({r.x+3,r.y+r.h-1,r.w-6,1},Color{0,0,0,55});
        }
        center(title,r,size,on?black:hover?text:low,true);
        zone(r,a,i,j,k,help.empty()?title:help);
    }
    static Color whiteGlass(uint8_t alpha) {return {220,237,255,alpha};}
    void glowLine(float x,float top,float len) {
        box({x-5,top,11,len},gold.withAlpha(10));
        box({x-2,top,5,len},gold.withAlpha(27));
        box({x,top,1.5f,len},gold);
    }
    void play(Rect r,Color tint) {
        for (int i=0;i<12;++i) box({r.x+r.w/2-4,r.y+r.h/2-6+i,11-std::abs(i-5.5f)*1.75f,1},tint);
    }
    float level(float peak) {return std::clamp((20*std::log10(std::max(.0001f,peak))+60)/66,0.f,1.f);}
    void meter(Rect r, const Track& t) {
        const auto m=e.stripMeter(t.id);
        box(r,black,2);
        const float lane=std::floor((r.w-1)*.5f);
        const float left=level(m.left),right=level(m.right);
        if(r.w>=12 && r.h>=40) {
            for(float d:{-48.f,-24.f,-12.f,-6.f,0.f}){
                const float band=r.y+r.h*(1-(60+d)/66);
                box({r.x+1,band,r.w-2,1},d==0?gold.withAlpha(92):whiteGlass(36));
            }
            box({r.x+lane,r.y+2,1,r.h-4},whiteGlass(20));
        }
        for(float a=0;a<r.h-2;a+=4) {
            const float n=a/r.h;
            if(n>=std::max(left,right)) break;
            const auto tint=n>=60.f/66?coral:n>.79f?gold:mint;
            if(n<left) box({r.x,r.y+r.h-a-3,lane,3},tint);
            if(n<right) box({r.x+lane+1,r.y+r.h-a-3,r.w-lane-1,3},tint);
        }
        if(m.peak>=1) box({r.x,r.y,r.w,3},coral);
    }
    void dial(float x,float y,float r,float t,Color col) {
        t=std::clamp(t,0.f,1.f);
        const float start=2.34f, end=start+4.74f*t;
        c.fillEllipse(x,y+2,r,r,black);
        c.fillEllipse(x,y,r-2,r-2,rgb(0x3e424b));
        c.fillEllipse(x,y+1,r-4,r-4,rgb(0x272a31));
        c.arc(x,y,r,start,start+4.74f,rgb(0x494e59),2.3f);
        if (t>.001f) c.arc(x,y,r,start,end,col,2.5f);
        c.line(x+std::cos(end)*r*.34f,y+std::sin(end)*r*.34f,x+std::cos(end)*(r-4),y+std::sin(end)*(r-4),text,2);
    }
    #include "ui/ArrangeMenu.inc"
    std::vector<S> markerTips;
    template<class Position>
    void markerLabels(Position at,float left,float right,float top,float bottom,bool overview,bool compact) {
        std::vector<std::pair<float,size_t>> marks;
        for(size_t j=0;j<p.markers.size();++j) {
            const auto px=at(p.markers[j].quarter);
            if(px>=left && px<right)marks.emplace_back(px,j);
        }
        std::sort(marks.begin(),marks.end());
        for(size_t j=0;j<marks.size();++j) {
            auto [px,index]=marks[j];
            const auto& name=p.markers[index].name;
            const float next=j+1<marks.size()?marks[j+1].first:right;
            const float size=overview?11:14;
            const float tx=px+(overview?8:11);
            const float tw=c.textWidth(name,size,true);
            bool room=tx+tw+4<=next && !compact;
            if(!overview) {
                // Reserve the flag bounds too, including markers to the left of OUT.
                if(p.punchIn && tx<at(p.loopStart)+28 && tx+tw>at(p.loopStart)-2)room=false;
                if(p.punchOut && tx<at(p.loopEnd)+2 && tx+tw>at(p.loopEnd)-36)room=false;
            }
            const bool hot=s.my>=top && s.my<bottom && s.mx>=px-4 && s.mx<=std::max(px+5,room?tx+tw:px+5);
            const auto ink=hot?text:gold;
            if(overview)box({px,compact?top:top+14,1,bottom-top-(compact?0:14)},ink.withAlpha(143));
            if(!compact) {
                if(room)box({px,top+1,tw+tx-px+3,bottom-top-1},black.withAlpha(hot?177:105),3);
                const float y=top+(overview?2:3);
                box({px,y,1.5f,bottom-y-1},ink);
                if(next-px>=9) {
                    for(int i=0;i<(overview?5:7);++i)box({px+1+i,y,1,7.f-i*.68f},ink);
                }
                if(room)label(name,tx,top,size,hot?text:gold,true,tw+2);
            }
            if(s.my>=top && s.my<bottom && s.mx>=px-4 && s.mx<=std::max(px+5,room?tx+tw:px+5))
                markerTips.push_back(name);
        }
    }
    void markerHover() {
        if(markerTips.empty() || s.drag.action!=A::None || s.picking || s.fileMenu || s.headerPopup.open() ||
           s.timeSelection.menu || s.pluginBrowserOpen || s.analysis.open || s.monitor.open || s.exportOpen)return;
        float width=0;
        for(auto& tip:markerTips)width=std::max(width,c.textWidth(tip,14,true));
        width=std::min(w-16,width+22);
        const float height=std::min(h-16,12+20.f*markerTips.size());
        const float x=std::clamp(s.mx+9,6.f,w-width-7),y=std::clamp(s.my+17,6.f,h-height-7);
        box({x,y,width,height},black,5);
        for(int j=0;j<int(markerTips.size()) && j*20<height-12;++j)
            label(markerTips[j],x+9,y+6+j*20,14,gold,true,width-16);
    }
    void songOverview() {
        const float height=s.overviewHeight(h);
        if(height<=0) return;
        const float top=s.scope.extent(h),x=w<1130?128.f:158.f,right=w-7;
        const bool compact=height<40;
        const Rect strip{x,top+3,right-x,height-6};
        const double range=s.overviewRange(),bar=4.*std::max(1,p.numerator)/std::max(1,p.denominator);
        const bool hovering=strip.contains(s.mx,s.my);
        const auto q=e.playhead();
        auto at=[&](double beat){return x+float(std::clamp(beat/range,0.,1.))*strip.w;};
        const auto cursor=hovering?range*(s.mx-x)/strip.w:q;
        const float y=strip.y+(compact?2:16);
        const float bottom=top+height-7;
        box({0,top,w,height},desk);
        box({0,top+height-1,w,1},edge);
        if(compact) center(hovering?position(cursor,p):"OVERVIEW",{5,top,x-10,height},12,hovering?gold:low);
        else {
            label("OVERVIEW",13,top+7,12,low,true);
            label(position(cursor,p),13,top+23,15,hovering?gold:text,true);
        }
        box(strip,black,3);
        // Draw in song coordinates. Empty audio returns take no vertical space.
        const int rows=int(std::count_if(p.tracks.begin(),p.tracks.end(),[](const Track& t){return !t.clips.empty();}));
        const float step=(bottom-y)/std::max(1,rows);
        int row=0;
        for(int i=0;i<int(p.tracks.size());++i) {
            const auto& t=p.tracks[i];
            if(t.clips.empty()) continue;
            const auto ink=color(i).withAlpha(t.mute?64:i==s.row?255:210);
            const float topY=std::floor(y+step*row);
            const float lane=std::max(1.f,std::floor(y+step*(row+1))-topY-(step>=3?1.f:0.f));
            for(const auto& clip:t.clips) {
                if(clip.lengthQ<=0 || clip.startQ+clip.lengthQ<=0 || clip.startQ>=range) continue;
                const float l=std::min(right-1,std::floor(at(clip.startQ)));
                const float r=std::floor(at(clip.startQ+clip.lengthQ));
                box({l,topY,std::max(1.f,r-l-(r-l>5?1.f:0.f)),lane},ink);
            }
            ++row;
        }
        // Use the project meter and avoid rendering one tick per bar on long songs.
        double stride=1;
        while(stride*bar*strip.w/range<64) stride*=2;
        for(double b=0;b*bar<range;b+=stride) {
            const float px=at(b*bar);
            box({px,y,1,bottom-y},black.withAlpha(105));
            if(!compact && p.markers.empty() && px+38<right)
                label(num(b+1),px+4,strip.y,11,muted,true);
        }
        markerLabels(at,x,right,strip.y,bottom,true,compact);
        const float l=std::min(right-2,at(s.left)),r=std::max(l+2,at(s.left+s.span));
        box({x,y,l-x,bottom-y},black.withAlpha(123));
        box({r,y,right-r,bottom-y},black.withAlpha(123));
        const auto frame=hovering || s.drag.action==A::Overview?text:low;
        c.strokeRect({l+.5f,y-.5f,r-l-1,bottom-y+1},frame,1);
        if(p.loop && p.loopEnd>p.loopStart)
            box({at(p.loopStart),bottom+2,at(p.loopEnd)-at(p.loopStart),2},gold);
        if(hovering) box({s.mx,y,1,bottom-y},text.withAlpha(200));
        const float playhead=std::clamp(at(q),x+1,right-1);
        const auto accent=e.recording()?coral:mint;
        box({playhead-2,y,4,bottom-y},black.withAlpha(185));
        box({playhead-1,y-1,2,bottom-y+3},accent);
        box({playhead-3,bottom+1,6,3},accent);
        zone(strip,A::Overview,-1,-1,-1,e.recording()?"Drag to pan or zoom   /   Seeking disabled while recording":
            "Click to seek   /   Shift for bars   /   Drag to scroll, down to zoom in   /   Wheel to zoom   /   Double-click to fit");
    }
    void chrome() {
        const float dy=head-96;
        box({0,dy+0,w,44},rgb(0x141519));
        for (int j=0;j<7;++j) {
            const float heights[]={5,11,21,13,26,16,8};
            box({16.f+j*4,dy+22-heights[j]*.5f,2.5f,heights[j]},gold,1);
        }
        const float tabStart=w<1060?51.f:146.f;
        if(tabStart>100) label("GHOVLZ",54,dy+9,22,text,true);
        const char* titles[]={"Arrange","Session","Perform","Mixer","Devices","Piano roll","Library","Assistant"};
        const float tab=std::min(103.f,(w-tabStart-423)/8);
        for (int i=0;i<8;++i) {
            Rect r{tabStart+i*tab,dy+3,tab-2,40};
            const bool libraryTab=i==int(View::Browser);
            bool on=libraryTab?s.showLibrary:int(s.view)==i;
            if(libraryTab) {
                Rect toggle{r.x+3,dy+9,r.w-6,27};
                const auto ink=on?mint:low;
                box(toggle,r.contains(s.mx,s.my)?edge:on?mint.withAlpha(21):raised,4);
                if(tab>=83) {
                    c.strokeRect({toggle.x+8,dy+16,14,12},ink,1);
                    box({toggle.x+10,dy+18,3,8},ink,1);
                    center("Library",{toggle.x+21,toggle.y,toggle.w-22,27},14,ink);
                } else center("Library",toggle,13,ink);
                zone(r,A::ToggleLibrary,-1,-1,-1,"Toggle left library   /   7   /   Ctrl+F to search");
                continue;
            }
            if (on || r.contains(s.mx,s.my)) box(r,on?rgb(0x302a23):raised,5);
            center(i==int(View::Piano) && tab<72?"Piano":titles[i],r,tab<67?12:tab<80?13:15,on?gold:low);
            if(on) {
                c.glass(r,5,.26f);
                box({r.x+8,dy+41,r.w-16,2},gold);
            }
            constexpr const char* hints[]={
                "Record and edit the song timeline   /   Tab for Session","Launch individual clips or whole scenes",
                "Play Session scenes on large pads with a live mixer","Inputs, sends and routing   /   Tab for Arrange",
                "Channel rack   /   Ctrl+Alt+4 to dock","Edit MIDI notes and velocities","Show or hide the device library",
                "Split stems, create MIDI or design an effect chain or ARC patch"};
            zone(r,A::ViewTab,i,-1,-1,S(titles[i])+"   /   "+num(i==7?9:i+1)+"   /   "+hints[i]);
        }
        const float titleX=tabStart+10+8*tab;
        const float titleWidth=w-titleX-(s.overviewView()?428:342);
        const S projectTitle=(s.dirty?"* ":"")+p.name;
        if(titleWidth>=95 || c.textWidth(projectTitle,13,true)<=titleWidth)
            label(projectTitle,titleX,dy+14,13,low,true,titleWidth);
        else if(s.dirty && titleWidth>14)c.fillEllipse(titleX+titleWidth-9,dy+22,3,3,gold);
        if(s.overviewView()) btn({w-417,dy+8,82,28},"Overview",A::ToggleOverview,-1,s.showOverview,gold,
            "Show or hide the arrangement overview in Arrange and Mixer   /   Ctrl+Alt+O",-1,-1,14);
        btn({w-331,dy+8,70,28},"Meters",A::Scope,-1,s.scope.visible,mint,
            "Analyzer Suite   /   Toggle top meters with Ctrl+Shift+F8",-1,-1,14);
        btn({w-257,dy+8,94,28},"MIDI Learn",A::MidiLearn,-1,s.midiLearn,s.learnTarget.empty()?lilac:gold,
            "Learn a MIDI controller   /   Ctrl+M",-1,-1,14);
        btn({w-159,dy+8,51,28},"Maps",A::MidiBindings,-1,s.midiBindingsOpen,lilac,
            "MIDI input and controller mappings   /   "+num(p.midiBindings.size())+" assigned",-1,-1,14);
        btn({w-104,dy+8,92,28},"Settings",A::Settings,-1,s.settingsOpen,gold,"Interface scale and plug-in folders   /   Ctrl+,",-1,-1,14);
        box({0,dy+44,w,51},desk);
        box({0,dy+44,w,1},whiteGlass(28));
        box({0,dy+45,w,20},whiteGlass(6));
        box({0,dy+95,w,1},edge);
        float x=10;
        auto file=[&](S name,A a,float len,S hint) {
            btn({x,dy+54,len,30},name,a,-1,false,gold,hint,-1,-1,14); x+=len+4;
        };
        file("File",A::FileMenu,42,"New, open, save and recent projects");
        file("Open",A::Open,48,"Ctrl+O to open   /   Previous save in File");
        file("Save",A::Save,45,"Save   /   Ctrl+S     Save as   /   Ctrl+Shift+S");
        file("Import",A::Import,60,"Import WAV at the playhead");
        file("Export",A::Export,58,"Export arrangement to WAV   /   Ctrl+Shift+R");
        if (w>=1090) {
            x+=10; file("Undo",A::Undo,48,"Undo   /   Ctrl+Z"); file("Redo",A::Redo,48,"Redo   /   Ctrl+Y");
        }
        x=std::max(x+6,w*.5f-236);
        btn({x,dy+53,32,32},"|<",A::Home,-1,false,gold,"Return to start   /   Home");
        Rect go{x+37,dy+53,40,32};
        btn(go,"",A::Play,-1,e.playing(),mint,"Play or pause   /   Space");
        if (e.playing()) {
            box({go.x+15,dy+63,3,12},black); box({go.x+22,dy+63,3,12},black);
        } else play(go,mint);
        btn({x+82,dy+53,34,32},"",A::Stop,-1,false,gold,"Stop   /   Press again to rewind");
        box({x+94,dy+64,10,10},text,1);
        btn({x+121,dy+53,34,32},"",A::Record,-1,e.recording(),coral,"Record armed audio and MIDI tracks   /   F9");
        c.fillEllipse(x+138,dy+69,6,6,e.recording()?black:coral);
        btn({x+162,dy+53,53,32},"Loop",A::Loop,-1,p.loop,gold,"Toggle loop   /   L");
        btn({x+220,dy+53,51,32},"Click",A::Metro,-1,p.metronome,gold,"Metronome   /   O");
        const Rect lead{x+276,dy+53,50,32};
        const auto leadInk=s.countInBars?gold:low;
        const auto beats=e.countInBeats();
        box(lead,lead.contains(s.mx,s.my)?edge:raised,4);
        center("COUNT",{lead.x,lead.y,lead.w,15},10,muted);
        center(s.countInBars?num(s.countInBars)+(s.countInBars==1?" bar":" bars"):"Off",
               {lead.x,lead.y+13,lead.w,18},12,leadInk);
        zone(lead,A::CountIn,-1,-1,-1,"Count-in before recording from stop   /   Off, 1, 2 or 4 bars   /   Shift+M");
        x+=333;
        box({x,dy+50,122,38},black,5);
        if(beats>0) {
            center("COUNT IN",{x,dy+52,76,21},12,gold);
            center(num(beats),{x+75,dy+50,45,32},21,gold);
            const int n=std::clamp(p.numerator,1,32);
            const int active=n-1-(beats-1)%n;
            for(int i=0;i<n;++i) box({x+4+114.f*i/n,dy+80,114.f/n-2,4},i==active?gold:edge,1);
        } else if(e.waitingForPunch() || e.finishingPunch()) {
            center(e.waitingForPunch()?"WAIT FOR IN":"PUNCH OUT",{x,dy+51,122,18},12,coral);
            center(position(e.playhead(),p),{x,dy+68,122,18},13,text);
        } else if(e.recording()) {
            const double elapsed=e.recordingSeconds();
            const int limit=std::max(1,e.recordingLimitSeconds());
            const int remaining=std::max(0,limit-int(elapsed));
            auto clock=[](int seconds) {
                char buffer[24];
                std::snprintf(buffer,sizeof(buffer),"%d:%02d",seconds/60,seconds%60);
                return S(buffer);
            };
            const bool warning=remaining<=30;
            const auto ink=warning?gold:coral;
            center("REC   "+clock(int(elapsed)),{x,dy+51,122,22},15,ink);
            center(clock(remaining)+" left",{x,dy+71,122,15},12,warning?ink:low);
            box({x,dy+86,122*std::clamp(float(elapsed/limit),0.f,1.f),2},ink);
        } else center(position(e.playhead(),p),{x,dy+50,122,38},18,gold);
        x+=128;
        btn({x,dy+50,90,38},num(p.bpm)+" BPM",A::Tempo,-1,false,gold,"Drag up or down to set tempo");
        x+=100;
        const bool recording=s.recordingControls();
        const S rec=recording?"Writing":s.automationArm?(s.clipAutomation?"Rec Clip":"Rec Track"):"Auto Rec";
        const float gap=w-x;
        const bool stack=gap<152;
        const float recW=stack?94.f:gap<204?69.f:87.f;
        const float listenW=stack?94.f:gap<204?66.f:97.f;
        const Rect ar{x,dy+(stack?48:53),recW,stack?20.f:32.f};
        const Rect listen{stack?x:x+recW+5,dy+(stack?70:53),listenW,ar.h};
        btn(ar,rec,A::AutoRecord,-1,s.automationArm,recording?coral:rgb(0xf49781),
            "Record automation during playback   /   Ctrl+Shift+A outside piano roll",-1,-1,stack || recW<80?13:14);
        btn(listen,listenW<80?"Listen":"Auto Listen",A::AutomationListen,-1,s.automationListen,mint,
            "Automation Listen   /   Touch a control to show its lane without recording   /   B to draw",-1,-1,stack?13:14);
        if(s.automationArm) box({ar.x+5,ar.y+ar.h-5,ar.w-10,2},recording?text:black.withAlpha(98));
        x=listen.x+listen.w+9;
        if (x+46<w) label(num(p.numerator)+"/"+num(p.denominator),x,dy+60,16,low,true);
        const float meterW=std::min(136.f,w-x-54);
        if(meterW>=25) {
            const float left=w-13-meterW;
            const auto levels=e.stripMeter(p.master.id);
            auto signal=[&](float y,float peak) {
                const float range=meterW-5;
                box({left,y,range,5},black,1);
                const float end=range*level(peak);
                box({left,y,std::min(end,range*.8f),5},mint,1);
                if(end>range*.8f) box({left+range*.8f,y,end-range*.8f,5},peak>=1.f?coral:gold,1);
                box({left+range+2,y,3,5},levels.peak>=1?coral:edge,1);
            };
            const S gain=num(e.stripValue(p.master,false),1)+" dB";
            if(meterW>=124) label("MASTER",left,dy+52,12,low,true);
            center(meterW<62?"OUT":gain,{left+(meterW>=124?59:0),dy+50,meterW-(meterW>=124?59:0),19},12,text);
            signal(dy+71,levels.left); signal(dy+78,levels.right);
            zone({left-2,dy+50,meterW+4,39},A::Volume,int(p.tracks.size()),-1,-1,
                "Master   "+gain+"   /   Drag to adjust   /   Double-click for unity");
        }
    }
#include "ui/PerformancePanel.inc"
#include "ui/ScopeStrip.inc"
#include "ui/MidiDrop.inc"

    void footer() {
        box({0,foot,w,28},rgb(0x131519));
        box({0,foot,w,1},edge);
        auto active=s.drag.action==A::None?s.hit(s.mx,s.my):s.drag;
        S message=s.status;
        if(e.recording() && (p.punchIn || p.punchOut)) {
            if(e.countInBeats()) message="Count-in   /   Enter cancels";
            else if(e.waitingForPunch()) message="Waiting for punch in   /   Enter cancels";
            else if(e.finishingPunch()) message="Punch out   /   Finishing latency compensation";
            else message=p.punchOut?"Recording   /   Stops at "+position(p.loopEnd,p):"Recording   /   Enter to finish";
        }
        if(message.empty() || active.action==A::Parameter || active.action==A::FocusDevice ||
           active.action==A::TrackOffset || active.action==A::GainTrim) message=active.hint;
        if (message.empty()) {
            switch(s.view) {
                case View::Piano: message=s.midiDraw?"Draw mode   /   Click to draw or erase   /   B returns to selection":
                    "Double-click to draw or erase   /   Alt + drag for velocity   /   Ctrl + U quantizes";break;
                case View::Mixer: message="Drag a fader   /   Click a device to edit it   /   Ctrl+R to rename a track";break;
                case View::Session: case View::Perform: message="Launch a clip or scene   /   Back to arrangement ends session playback";break;
                case View::Assistant: message="Mix to MIDI   /   OpenAI requests run only when you click Send";break;
                case View::Device: case View::Browser: message="Drag a title to reorder   /   Scroll the chain   /   Shift + drag for fine control";break;
                default: message="Drop WAV   /   Ctrl + wheel to zoom   /   Shift + wheel to scroll   /   Ctrl+R to rename";
            }
        }
        if (s.renaming) message=std::string(s.renameClip?"Rename clip    ":s.editingPan?"Pan    ":"Rename track    ")+s.renameText+"|     Enter to keep    /    Esc to cancel";
        const bool arrange=s.view==View::Arrangement;
        const bool learn=s.midiLearn && !s.renaming && !s.picking && !s.midiBindingsOpen;
        if(arrange) {
            const float end=(learn?w+296:w)-75;
            btn({end-552,foot+3,80,22},"Devices",A::Panel,1,s.panel==1,gold,"Show device chain   /   Ctrl+Alt+4 or Ctrl+Alt+D",-1,-1,14);
            btn({end-468,foot+3,70,22},"Mixer",A::Panel,2,s.panel==2,gold,"Show mixer   /   Ctrl+Alt+M",-1,-1,14);
            const bool audioClip=s.selected() && !s.selected()->mediaId.empty();
            btn({end-394,foot+3,86,22},audioClip?"Pitch":"Piano roll",A::Panel,3,s.panel==3,gold,
                audioClip?"Tune this voice   /   Double-click clip or Ctrl+Alt+3":"Show piano roll   /   Ctrl+Alt+3",-1,-1,14);
            btn({end-304,foot+3,71,22},"Guitar",A::Panel,4,s.panel==4,gold,"Scrolling tab and fretboard   /   Alt+G",-1,-1,14);
        }
        if (learn) return paintMidiLearn(c,s,{0,foot+1,w-(arrange?427.f:0.f),27});
        label(message,14,foot+6,14,low,false,w-(arrange?645:320));
        const bool online=S(f.audioBackend)!="Off";
        const Rect audio{w-298,foot+3,184,22};
        const bool hover=audio.contains(s.mx,s.my);
        const auto& runtime=s.audioPanel.asio;
        const auto rate=e.exportRate();
        S info=online?S(f.audioBackend)+"  "+num(rate/1000.,int(rate)%1000?1:0)+" kHz":"Audio offline";
        if(online && runtime.frames) info+="  "+num(runtime.frames)+" smp";
        else if(online && s.audioPanel.periodMs>0) info+="  "+num(s.audioPanel.periodMs,1)+" ms";
        else if(!online) info+="   /   Setup";
        box(audio,hover?edge:raised,4);
        c.fillEllipse(audio.x+11,foot+14,3,3,online?mint:coral);
        label(info,audio.x+21,foot+6,13,hover?text:low,true,audio.w-36);
        const float ax=audio.x+audio.w-10;
        c.line(ax-3,foot+17,ax,foot+14,low,1.4f);
        c.line(ax,foot+14,ax+3,foot+17,low,1.4f);
        zone(audio,A::AudioSetup,1,-1,-1,"Open Audio setup   /   "+s.audioPanel.outputName);
        const auto load=e.performance();
        const Rect perf{w-108,foot+3,100,22};
        const bool perfHover=perf.contains(s.mx,s.my);
        box(perf,perfHover?edge:raised,4);
        center("DSP  "+num(load.load,load.load>=100?0:1)+"%",perf,13,loadColor(load.load));
        box({perf.x+3,perf.y+20,94*std::clamp(load.load/100,0.f,1.f),2},loadColor(load.load));
        zone(perf,A::Performance,-1,-1,-1,"Performance   /   Ctrl+Shift+F10");
    }
    void divider(Rect r,A action,bool vertical,const S& hint,int index=-1) {
        const bool active=s.drag.action==action || r.contains(s.mx,s.my);
        const float cx=r.x+r.w*.5f,cy=r.y+r.h*.5f;
        if(vertical) {
            box({cx-1,r.y,2,r.h},active?gold:edge);
            box({cx-2,cy-21,4,42},active?gold:muted,2);
        } else {
            box({r.x,cy-1,r.w,2},active?gold:edge);
            box({cx-24,cy-2,48,4},active?gold:muted,2);
        }
        zone(r,action,-1,index,-1,hint+"   /   Double-click to reset");
    }
    #include "ui/NativeBrowser.inc"

    void stripButtons(int i,float x,float y,float bw,bool compact=false) {
        auto& t=*s.track(i);
        btn({x,y,bw,20},"M",A::Mute,i,t.mute,coral,"Mute "+t.name,-1,-1,13);
        if (t.type==TrackType::Audio || t.type==TrackType::Midi || t.type==TrackType::Group) {
            btn({x+bw+3,y,bw,20},"S",A::Solo,i,t.solo,gold,"Solo "+t.name,-1,-1,13);
            if(t.type==TrackType::Group) {
                center("G",{x+bw*2+6,y,bw,20},13,mint);
                return;
            }
            if(!t.pluginSource.empty()) {
                center(num(t.pluginBus+1),{x+bw*2+6,y,bw,20},13,mint);
                return;
            }
            btn({x+bw*2+6,y,bw,20},"R",A::Arm,i,t.arm,coral,t.type==TrackType::Midi?"Arm for MIDI recording":
                "Arm "+t.name+(t.monitoring==Monitoring::Auto?"   /   Monitor while armed":t.monitoring==Monitoring::In?"   /   Always monitor":"   /   Monitoring off"),-1,-1,13);
        }
    }
    void drumPads(Rect r,Device& drum,int slot) {
        const bool compact=r.h<98;
        const float padW=(r.w-12)/4,padH=(r.h-5)*.5f;
        const Color inks[]={rgb(0xff9251),rgb(0xfe7977),gold,gold,mint,mint,lilac,lilac};
        constexpr const char* shortNames[]={"Kick","Snare","CH","OH","Rack","Floor","Crash","Ride"};
        for(int i=0;i<8;++i) {
            const int note=int(std::round(drum.get("note"+num(i))));
            const float level=std::clamp(drumPadLevel(drum,i),0.f,1.f);
            const auto ink=inks[i];
            Rect pad{r.x+i%4*(padW+4),r.y+i/4*(padH+5),padW,padH};
            const bool down=s.drag.action==A::Key && s.drag.row==s.row && s.drag.index==slot && s.arcKey==note;
            box(pad,background,5);
            box(pad,ink.withAlpha(down?160:pad.contains(s.mx,s.my)?84:27+int(90*level)),5);
            box({pad.x+5,pad.y+1,pad.w-10,2},ink.withAlpha(135),1);
            if(level>0) box({pad.x+4,pad.y+pad.h-5,(pad.w-8)*level,3},ink,1);
            const auto title=padW<85?S(shortNames[i]):S(drumNames[i]);
            center(title,{pad.x,pad.y+(compact?0:padH*.11f),pad.w,compact?padH:padH*.44f},padW<72?12:15,text);
            if(!compact) center(num(note),{pad.x,pad.y+padH*.54f,pad.w,padH*.34f},13,ink);
            zone(pad,A::Key,s.row,slot,note,S(drumNames[i])+"   /   MIDI "+num(note)+"   /   Click to play");
        }
    }
    #include "ui/ColorControls.inc"
    #include "ui/AnalogControls.inc"
    #include "ui/EffectControls.inc"
    #include "ui/LayerPanel.inc"
    void tunerDial(Rect r,Device& d) {
        const auto reading=readTuner(d);
        const bool active=reading.midi>=0;
        const bool ok=active && std::abs(reading.cents)<=3;
        const bool large=r.h>=130;
        const auto ink=!active?muted:ok?mint:gold;
        const char* notes[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        const S note=active?S(notes[reading.midi%12])+num(reading.midi/12-1):"--";
        const S delta=active?(reading.cents>0?S("+"):S(""))+num(reading.cents,1)+" ct":S("");
        const S prompt=d.effectivelyBypassed()?"Bypassed":!active?"Play one note":ok?"In tune":reading.cents<0?"Tune up":"Tune down";
        box(r,black,5);
        const float line=r.y+r.h*(large?.63f:.67f),left=r.x+13,width=r.w-26,mid=left+width*.5f;
        const float mark=large?14.f:8.f;
        const float top=r.y+(line-r.y-mark)*.5f;
        const bool narrow=r.w<265;
        const float unit=r.w*.3333f;
        center(note,{r.x,top-18,unit,36},large?std::min(48.f,unit*.51f):23.f,ink,true);
        center(prompt,{r.x+unit-7,top-13,unit+14,26},narrow?11.f:large?19.f:14.f,active?ink:low,true);
        center(delta,{r.x+2*unit,top-13,unit,26},narrow?12.f:large?19.f:14.f,ink,true);
        box({left,line-1,width,2},edge);
        box({mid-width*.03f,line-mark,width*.06f,2*mark},mint.withAlpha(ok?80:32),3);
        for(int i=-10;i<=10;++i) {
            const float x=mid+width*i/20;
            float tick=i%2?mark*.36f:mark*.72f;
            if(!i)tick=mark;
            box({x-.5f,line-tick,1,tick*2},!i?mint:i%2?edge:muted);
        }
        if(active) {
            const float x=mid+width*reading.cents/100;
            box({x-2,line-mark-2,4,2*mark+4},ink,2);
            c.fillEllipse(x,line-mark-1,3,3,ink);
        }
        const float y=r.y+r.h-20;
        if(r.h>=87) {
            label("-50",left,y,12,muted,true);
            center(active?num(reading.hz,2)+" Hz":"A4   "+num(d.get("reference"),1)+" Hz",{r.x+38,y-2,r.w-76,20},13,active?text:low,true);
            label("+50",left+width-24,y,12,muted,true);
        }
    }
    void compactEq(Rect r,Device& d,int index,Color tint) {
        const int page=s.pages.try_emplace(d.id,2).first->second;
        const int band=page>=0 && page<8?page:2;
        const bool shortRack=r.h<148;
        const float knobs=std::clamp(r.h*.34f,42.f,76.f),tabH=shortRack?17:21;
        const float tabY=r.y+r.h-knobs-tabH-3;
        std::array<Rect,8> handles{};
        const auto plot=drawDockEq(c,{r.x,r.y,r.w,tabY-r.y-3},d,tint,float(e.exportRate()),band,handles);
        for(int i=0;i<8;++i) {
            const int base=i*5;
            if(handles[i].w>0) {
                const bool q=d.params[base+1].effectiveTarget()>=3;
                zone(handles[i],A::Parameter,s.row,index,base+2,"Band "+num(i+1)+
                    "   /   Drag horizontally for frequency, vertically for "+(q?"Q":"gain")+"   /   Shift for fine changes");
                s.targets.back().plot=plot;
            }
            const float step=(r.w+2)/8;
            Rect tab{r.x+step*i,tabY,step-2,tabH};
            const bool enabled=d.params[base].effectiveTarget()>=.5f;
            box(tab,i==band?gold:tab.contains(s.mx,s.my)?edge:raised,3);
            center(num(i+1),tab,shortRack?11:12,i==band?black:enabled?text:muted,true);
            if(enabled)box({tab.x+4,tab.y+tab.h-2,tab.w-8,2},i==band?black:mint,1);
            zone(tab,A::Page,s.row,index,i-page,"Select EQ band "+num(i+1));
        }
        const float y=r.y+r.h-knobs;
        const float buttonW=std::clamp(r.w*.23f,51.f,80.f);
        const auto offset=5*band;
        const auto mode=std::clamp(int(d.params[offset+1].effectiveTarget()),0,6);
        const bool enabled=d.params[offset].effectiveTarget()>=.5f;
        constexpr const char* types[]={"Bell","Lo shelf","Hi shelf","Notch","Band","HP","LP"};
        const float bh=std::min(24.f,(knobs-3)*.5f),by=y+(knobs-2*bh-3)*.5f;
        btn({r.x,by,buttonW,bh},enabled?"On":"Off",A::Parameter,s.row,enabled,mint,
            "Toggle band "+num(band+1),index,offset,12);
        btn({r.x,by+bh+3,buttonW,bh},types[mode],A::Parameter,s.row,false,gold,
            "Click to change filter type",index,offset+1,11.5f);
        const float w=(r.w-buttonW-3)/3;
        for(int j=0;j<3;++j) {
            const int control=offset+2+j;
            auto& param=d.params[control];
            const float v=std::clamp(param.effectiveTarget(),param.minV,param.maxV);
            const float amount=j==0?std::log(v/20)/std::log(1000.f):(v-param.minV)/(param.maxV-param.minV);
            const Rect cell{r.x+buttonW+3+j*w,y,w-1,knobs};
            const bool hot=cell.contains(s.mx,s.my);
            if(hot)box(cell,raised,3);
            if(param.automated()) box({cell.x+4,y,cell.w-8,2},mint);
            const bool withLabel=knobs>=55;
            const float top=withLabel?15:0;
            if(withLabel)center(j==0?"Freq":j==1?"Gain":"Q",{cell.x,y,cell.w,14},11,low);
            const float radius=std::clamp((knobs-top-20)*.5f,8.f,18.f);
            dial(cell.x+cell.w*.5f,y+top+(knobs-top-16)*.5f,radius,amount,effectKnobFill(amount));
            const S value=j==0?(v>=1000?num(v/1000,2)+"k":num(v)+" Hz"):j==1?
                (mode>=3?S("--"):num(v,1)+" dB"):(withLabel?S(""):S("Q "))+num(v,2);
            center(value,{cell.x,y+knobs-16,cell.w,16},cell.w<58?10.5f:11.5f,hot?text:low,true);
            zone(cell,A::Parameter,s.row,index,control,"Band "+num(band+1)+"   /   "+param.name+"   /   "+value+
                "   /   Shift for fine changes, double-click to reset");
        }
    }
    void rackPanel(float start,float y,float height,int index,float width,bool full) {
        auto& t=*s.track(s.row);
        auto& ds=t.devices[index];
        auto* d=e.device(ds.id);
        const bool off=d?d->effectivelyBypassed():ds.bypass;
        const Color tint=off?muted:color(s.row);
        Rect r{start,y,width,height};
        box({start,y+2,width,height},Color{0,0,0,75},6);
        box(r,desk,6); box({start,y,width,32},raised,5);
        c.glass({start,y,width,32},5,.67f);
        box({start+4,y,width-8,1},whiteGlass(30));
        if(!d) if(auto why=e.inactiveReason(ds.id);!why.empty()) {
            label(ds.name,start+12,y+7,15,low,true,width-52);
            zone({start,y,width-38,32},A::EditDevice,s.row,index,0,why+"   /   Drag to a compatible track");
            btn({start+width-34,y+4,26,24},"x",A::RemoveDevice,s.row,false,coral,"Remove inactive device",index);
            label("Inactive   /   State preserved",start+12,y+44,14,gold,true,width-24);
            label(why,start+12,y+67,13,text,false,width-24);
            return;
        }
        const bool deviceFocus=s.focus==Studio::Focus::Rack && s.focusDeviceId==ds.id;
        if(deviceFocus)box({start+7,y+30,width-14,2},gold,1);
        if(!off) c.fillEllipse(start+16,y+16,7,7,mint.withAlpha(23));
        box({start+1,y+32,width-2,1},edge);
        c.fillEllipse(start+16,y+16,5,5,off?muted:mint);
        zone({start,y,30,32},A::Bypass,s.row,index,-1,"Toggle bypass");
        const bool bank=d && !factoryPresets(ds.type).empty();
        const bool expandable=isChainEffect(ds.type) || isLayerRack(ds.type);
        const bool wide=s.view==View::Device && s.wideDevice==ds.id;
        const bool split=d && ds.type=="vst3" && d->outputBuses()>1 && s.track(s.row)->type==TrackType::Midi;
        const float focusW=split?49.f:expandable?53.f:0.f;
        const float need=ds.type=="arc"?89.f:std::clamp(c.textWidth(ds.name,15,true)+14.f,61.f,142.f);
        const float presetW=bank?std::clamp(width-117.f-focusW-need,70.f,178.f):0;
        const float titleW=width-117-presetW-focusW;
        const bool vst=ds.type=="vst3" || ds.type=="vst2";
        const S openEditor="Open "+ds.name+" in its own window";
        label(ds.type=="arc"?(titleW>=135?"ARC  /  Open synth":"ARC  /  Edit"):ds.name,
            start+30,y+7,15,off?muted:deviceFocus || ds.type=="arc"?gold:text,true,titleW-(vst?67:3));
        zone({start+30,y,titleW-(vst?65:0),32},A::EditDevice,s.row,index,0,
             (vst?openEditor:"Open "+ds.name)+"   /   Drag to move   /   Ctrl + drag to copy");
        if(expandable)
            btn({start+30+titleW,y+4,49,24},wide?"Fit":isLayerRack(ds.type)?"Build":full?"Wide":"Open",A::FocusDevice,s.row,wide,gold,
                wide?"Return to the full device chain":"Expand "+ds.name+" in Devices",index,-1,13);
        if(vst) {
            const Rect open{start+titleW-34,y+4,60,24};
            btn(open,"",A::EditDevice,s.row,false,gold,openEditor,index,-1,13);
            center("Open",{open.x+1,open.y,42,24},13,text,true);
            const float ax=open.x+52,ay=open.y+8;
            c.line(ax-8,ay+8,ax,ay,gold,1.6f);
            c.line(ax-6,ay,ax,ay,gold,1.6f);c.line(ax,ay,ax,ay+6,gold,1.6f);
        }
        if(split) btn({start+titleW+29,y+4,46,24},"Outs",A::SplitOutputs,s.row,false,mint,
            "Add missing returns for outputs 2 to "+num(d->outputBuses())+"   /   Keep output 1 on its current channel",index,-1,13);
        if (bank) {
            const int match=matchingPreset(*d);
            const S title=match<0?"Custom":factoryPresets(ds.type)[match].name;
            Rect pop{start+width-87-presetW,y+4,presetW,24};
            box(pop,pop.contains(s.mx,s.my)?edge:background,4);
            const float popFont=presetW<84?12.f:14.f;
            label(title,pop.x+6,y+(32-popFont)*.5f-1,popFont,match<0?low:gold,true,presetW-21);
            float arrow=pop.x+presetW-12;
            c.line(arrow-3,y+15,arrow,y+18,low,1.5f);
            c.line(arrow,y+18,arrow+3,y+15,low,1.5f);
            zone(pop,A::BrowsePresets,s.row,index,-1,title+"   /   Browse, load or save presets");
        }
        float x=start+width-82;
        if (index>0) btn({x,y+4,23,23},"<",A::ShiftDevice,s.row,false,gold,"Move earlier",index,-1);
        if (index+1<int(t.devices.size())) btn({x+25,y+4,23,23},">",A::ShiftDevice,s.row,false,gold,"Move later",index,1);
        btn({x+51,y+4,26,23},"x",A::RemoveDevice,s.row,false,coral,"Remove "+ds.name,index);
        if (!d) {center("Unavailable",{start,y+40,width,35},15,muted);return;}
        const bool arc=ds.type=="arc";
        const bool effect=isChainEffect(ds.type) || vst ||
            ds.type=="arpeggiator" || ds.type=="chord" || ds.type=="velocity";
        const bool drive=ds.type=="saturator";
        const bool colorFx=ds.type=="tape" || ds.type=="analog";
        const float rail=full?42.f:30.f;
        drawMeterEdges(c,s,{start+3,y+35,width-6,height-38},*d,s.row,index,rail);
        start+=rail+2;
        width-=2*(rail+2);
        if(isLayerRack(ds.type)) {
            const float inset=!full && height>=118?std::clamp((height-115)*.48f,17.f,44.f):0.f;
            if(inset>0)drawDockDisplay(c,{start+5,y+37,width-10,inset},*d,tint,float(e.exportRate()),float(p.bpm));
            layerPanel({start+3,y+40+inset,width-6,height-46-inset},index,ds,*d,wide);
            return;
        }
        float controls=y+35;
        if(ds.type=="eq" && !full) {
            compactEq({start+5,y+37,width-10,height-42},*d,index,tint);
            return;
        }
        if(ds.type=="tuner" && !full) {
            const float extra=height>=132?29.f:0.f;
            const Rect dialBox{start+5,y+38,width-10,height-44-extra};
            tunerDial(dialBox,*d);displayGlass(c,dialBox);
            if(extra>0) {
                for(int i=0;i<3;++i) {
                    auto& control=d->params[i];
                    Rect cell{start+4+i*(width-6)/3,y+height-31,(width-6)/3-3,26};
                    const auto v=control.effectiveTarget();
                    box(cell,cell.contains(s.mx,s.my)?edge:raised,3);
                    center(fxValue(*d,control,v),cell,12,i==2 && v>.5f?coral:low,true);
                    zone(cell,A::Parameter,s.row,index,i,i==2?"Click to mute or pass audio":i?"Input gate in dB   /   Drag to adjust":"A4 reference pitch   /   Drag to adjust");
                }
            }
            return;
        }
        if(ds.type=="beatbox" && !full && height>106) {
            drumPads({start+5,y+39,width-10,height-45},*d,index);
            return;
        }
        if(!full){
            // Match the EQ Eight inset, keeping every original quick control below.
            const float inner=height-42;
            const float knobs=std::clamp(inner*.34f,42.f,76.f);
            const float graphH=std::clamp(inner-knobs-(inner<148?17:21)-6,20.f,std::max(20.f,inner-51));
            const Rect display{start+5,y+37,width-10,graphH};
            drawDockDisplay(c,display,*d,tint,float(e.exportRate()),float(p.bpm));
            controls=display.y+graphH+3;
        }
        if (full) {
            const bool shallow=colorFx && height<380;
            const float graphH=ds.type=="analyzer"?std::max(108.f,height-221.f):
                shallow?std::max(62.f,height-278.f):
                colorFx?std::clamp(std::min(height*(height<680?.235f:.28f),height-298.f),82.f,314.f):
                drive && height>=564?height*.49f:
                ds.type=="eq"?std::clamp(height*(width>640?.52f:.42f),100.f,600.f):
                effect && !drive && !vst?std::clamp(height*(width>590?.435f:.36f),90.f,470.f):
                std::clamp(height*.33f,90.f,282.f);
            Rect graph{start+10,y+42,width-20,graphH};
            if(ds.type=="tuner") tunerDial(graph,*d);
            else if(ds.type=="beatbox") drumPads(graph,*d,index);
            else if(ds.type=="analog") {
                const float key=graph.w<350?49.f:64.f;
                if(graph.w>=235) {
                    box({graph.x,graph.y,key-5,graph.h},background,4);
                    const float hPlot=graph.h-43, residual=std::clamp(hPlot*.22f,10.f,26.f);
                    const float mid=graph.y+22+(hPlot-residual-4)*.5f;
                    center("OUT",{graph.x,graph.y+1,key-5,19},11.5f,low);
                    if(hPlot>=84) {
                        center("+1",{graph.x,graph.y+17,key-5,16},11.5f,low,false);
                        center("-1",{graph.x,graph.y+10+hPlot-residual,key-5,16},11.5f,low,false);
                    }
                    center("0",{graph.x,mid-8,key-5,16},11.5f,low,false);
                    center("L-R",{graph.x,graph.y+14+hPlot-residual*.5f,key-5,16},11.5f,lilac);
                    center("Band",{graph.x,graph.y+graph.h-20,key-5,19},12,low);
                    graph.x+=key; graph.w-=key;
                }
                drawEffectGraph(c,graph,*d,tint,float(e.exportRate()),float(p.bpm));
            }
            else if (drive) drawDistortionGraph(c,graph,*d,tint,std::clamp(s.driveStages[ds.id],0,3));
            else if (ds.type=="analyzer") drawSpectrum(c,graph,*d,tint);
            else if(ds.type=="sampler" || ds.type=="wavetable") {
                box(graph,background,5);
                label(ds.type=="sampler"?"AMP  /  AR":"AMP  /  ADSR",graph.x+8,graph.y+4,14,tint,true);
                label("Drag nodes or bends",graph.x+graph.w-144,graph.y+4,14,low);
                paintEnvelope(c,s,*d,s.row,index,{graph.x+5,graph.y+25,graph.w-10,graph.h-31},tint,"");
            } else {
                std::array<Rect,8> handles{};
                drawEffectGraph(c,graph,*d,tint,float(e.exportRate()),float(p.bpm),&handles);
                for(int i=0;i<8;++i) if(handles[i].w>0) {
                    const bool eq=ds.type=="eq";
                    const int frequency=eq?i*5+2:1;
                    const bool resonance=!eq || d->params[frequency-1].effectiveTarget()>=3;
                    const S name=eq?"Band "+num(i+1):"Filter";
                    zone(handles[i],A::Parameter,s.row,index,frequency,
                         name+"   /   Drag for frequency and "+(resonance?"resonance":"gain")+"   /   Shift for fine changes");
                    s.targets.back().plot={graph.x+10,graph.y+22,graph.w-20,graph.h-43};
                }
            }
            if(ds.type=="analyzer" || ds.type=="tuner" || ds.type=="arc" || ds.type=="wavetable" || ds.type=="sampler")
                displayGlass(c,graph);
            if(vst && d->type!="missing")
                btn({graph.x+graph.w-98,graph.y+4,94,23},"Save preset",A::SavePreset,s.row,false,mint,
                    "Save these plug-in settings to Library > Presets > User",index,-1,13);
            controls=y+(shallow?45:50)+graphH;
            for (int z=0; z<2;++z) {
                Rect trim{start+10+(width-15)*.5f*z,controls,(width-25)*.5f,shallow?22.f:29.f};
                float v=z?d->effectiveOutputTrim():d->effectiveInputTrim();
                box(trim,trim.contains(s.mx,s.my)?edge:raised,4);
                center(S(z?"Out trim  ":"In trim  ")+(v>0?"+":"")+num(v,1)+" dB",trim,14,v==0?low:gold);
                zone(trim,A::GainTrim,s.row,index,z,"Drag to trim in 0.1 dB steps   /   Double-click to reset");
            }
            controls+=shallow?26:38;
        }
        const float room=height-(controls-y);
        if (colorFx && full) {
            if(ds.type=="analog") analogControls({start+10,controls,width-20,room-6},*d,index,tint);
            else tapeControls({start+10,controls,width-20,room-6},*d,index,tint);
            return;
        }
        if (drive && full) {
            paintDriveControls(c,s,{start+10,controls,width-20,room-5},*d,s.row,index,tint);
            return;
        }
        if(full && effect && !vst) {
            fxGrid({start+10,controls,width-20,room-6},*d,index,tint);
            return;
        }
        const int cols=drive?4:!full && ds.type=="analog"?4:std::clamp(int((width-18)/72),3,6);
        const int lines=full?std::max(1,int((room-(arc?45:24))/102)):1;
        const int per=cols*lines;
        constexpr const char* quick[]={"cut1","res1","ampR","output","ampA","sublevel",
            "ampD","ampS","lfoRate","lfoCut","fx2mix","fx3mix"};
        const int n=arc?std::min(per,int(std::size(quick))):drive?4:int(d->params.size());
        int page=0;
        if(full) {
            auto& saved=s.pages[ds.id];
            page=saved=std::clamp(saved,0,std::max(0,(n-1)/per));
        }
        const float dh=std::min(138.f,(room-(arc && full && room>=124?43:n>per&&full?24:2))/lines);
        const float dw=(width-14)/cols;
        for (int a=0;a<per && page*per+a<n;++a) {
            int j=page*per+a;
            if (!full && ds.type=="analog") {
                const bool four=d->find("bands")->effectiveTarget()>=.5f;
                constexpr int classic[]={2,4,6,9,12,13},quad[]={2,4,19,6,9,12};
                j=(four?quad:classic)[a];
            }
            if (ds.type=="dyn" && j<18) {
                // Keep audible macros on the first row even in a shallow dock.
                constexpr int order[]={13,6,14,12,7,15,8,9,10,11,16,17,0,1,2,3,4,5};
                j=order[j];
            }
            if (arc) {
                auto* control=d->find(quick[a]);
                if (!control) continue;
                j=int(control-d->params.data());
            }
            auto& param=d->params[j];
            float v=param.effectiveTarget();
            float amount=(v-param.minV)/std::max(.00001f,param.maxV-param.minV);
            if (param.minV>0 && param.maxV/param.minV>100)
                amount=std::log(std::max(v,param.minV)/param.minV)/std::log(param.maxV/param.minV);
            Rect cell{start+7+a%cols*dw,controls+a/cols*dh,dw-1,dh};
            if (cell.contains(s.mx,s.my)) box(cell,raised,4);
            if (param.automated()) box({cell.x+9,cell.y+1,cell.w-18,2},mint);
            const float radius=full?std::clamp((dh-44)/2,10.f,22.f):std::clamp((dh-34)/2,7.f,17.f);
            const bool fxControl=effect || (arc && param.id.starts_with("fx"));
            dial(cell.x+dw/2,cell.y+dh*.51f,radius,amount,fxControl?effectKnobFill(amount):tint);
            const char* labels[]={"Cutoff 1","Res 1","Release","Output","Attack","Sub",
                "Decay","Sustain","LFO rate","LFO cut","Delay","Reverb"};
            S knobName=arc?labels[a]:param.name;
            if(!full && ds.type=="analog") {
                constexpr const char* names[]={"Low","Lo mid","Hi mid","High"};
                if(d->find("bands")->effectiveTarget()>=.5f) knobName=names[a];
                else knobName=a==1?"Mid":a==2?"High":a==3?"Drift":"Low";
            }
            if (ds.type=="dyn") {
                if (j==6) knobName="Down dB";
                if (j==14) knobName="Up dB";
                if (j==7) knobName="Dn ratio";
                if (j>=18) {
                    const char* keys[]={"Down","Up","Gain","Atk x","Rel x","Depth"};
                    knobName=S(j<24?"L ":j<30?"M ":"H ")+keys[(j-18)%6];
                }
            }
            const float textH=!full?(dh<58?14.f:17.f):20.f;
            const float font=!full?(dh<58?10.5f:12.f):14.f;
            center(knobName,{cell.x,cell.y,dw-1,textH},font,low,false);
            S value=param.choices.empty()?val(v):param.choices[std::clamp(int(v),0,int(param.choices.size())-1)];
            if (ds.type=="dyn") {
                if (j==0) value=num(int(std::round(v)));
                if (j==12 || j==13 || (j>=18 && (j-18)%6==5)) value=num(int(std::round(v*100)))+"%";
                if (j==7 || j==15) value+=":1";
                if (j==8 || j==9) value+=" ms";
            }
            if(!full && effect && !vst && ds.type!="dyn" && ds.type!="tape" && ds.type!="saturator")
                value=fxValue(*d,param,v);
            center(value,{cell.x,cell.y+dh-textH,dw-1,textH},full?(dw<70?12:14):font,off?muted:tint);
            zone(cell,A::Parameter,s.row,index,j,param.name+"   /   "+value+(param.choices.empty()?"   /   Drag to adjust   /   Right-click to automate":"   /   Click to cycle   /   Alt+right-click to automate"));
        }
        if(arc && full && room>=124) {
            btn({start+10,y+height-37,width-20,28},"Open ARC editor",A::EditDevice,s.row,false,gold,"Edit this insert in a floating window",index);
        }
        if(n>per && full) {
            const float cx=start+width/2, py=y+height-22;
            if(page) btn({cx-61,py,24,20},"<",A::Page,s.row,false,gold,"Previous controls",index,-1);
            center(num(page+1)+" / "+num(1+(n-1)/per),{cx-36,py,72,20},13,low);
            if(page*per+per<n) btn({cx+37,py,24,20},">",A::Page,s.row,false,gold,"More controls",index,1);
        }
    }
    void rack(float x,float y,bool full) {
        auto& t=*s.track(s.row);
        float width=w-x;
        box({x,y,width,foot-y},rgb(0x101216));
        box({x,y,width,1},edge);
        btn({w-395,y+3,83,24},"+ Plug-in",A::PluginBrowser,s.row,false,mint,"Browse VST2 and VST3 plug-ins   /   Ctrl+Shift+P",-1,-1,14);
        btn({w-305,y+3,104,24},"FX chains",A::BrowseChains,s.row,false,mint,"Browse and save native effect chains",-1,-1,14);
        int count=int(t.devices.size());
        s.rackLead=s.rackTail=0;s.neighborWidth=0;
        int cols=std::max(1,int((width-8)/(full?355.f:302.f)));
        float cardW=std::min(full?520.f:430.f,(width-9)/cols);
        if(full && count>0 && count<=2 && std::any_of(t.devices.begin(),t.devices.end(),[](auto& d){
             return isChainEffect(d.type);
        })) {
            cols=std::min(count,cols);
            cardW=s.view==View::Device?(width-9)/cols:std::min(576.f,(width-9)/cols);
        }
        if(full && s.view==View::Device && !s.wideDevice.empty()) {
            const auto focus=std::find_if(t.devices.begin(),t.devices.end(),[&](const auto& d){return d.id==s.wideDevice;});
            if(focus==t.devices.end() || (s.movingDevice && !(s.libraryDrag && isLayerRack(focus->type)))) s.wideDevice.clear();
            else {
                s.rack=int(focus-t.devices.begin());
                cols=1;
                cardW=width-9;
                // Backfill from earlier slots at the end of the chain. Keep the
                // selected panel wide enough for its own full-size editor.
                const int neighbors=std::clamp(int((cardW-900)/485),0,count-1);
                if(neighbors>0){
                    s.neighborWidth=std::clamp((cardW-1120)/neighbors,440.f,590.f);
                    s.rackLead=std::clamp(neighbors/2, std::max(0,neighbors-(count-1-s.rack)),std::min(s.rack,neighbors));
                    s.rackTail=neighbors-s.rackLead;
                    cardW-=neighbors*s.neighborWidth;
                }
            }
        }
        if(full && count==1 && t.devices[0].type=="beatbox") cardW=std::min(width-9,738.f);
        s.rack=std::clamp(s.rack,0,std::max(0,count-cols));
        const bool overflow=count>cols;
        if(width>=620 && std::any_of(t.devices.begin(),t.devices.end(),[](auto& d){return allowedRackStage(d.type,true);}))
            btn({x+9,y+3,109,24},"Group rack",A::LayerGroup,-1,false,mint,"Wrap the first run of native devices as a parallel rack",-1,-1,13);
        else label(width<628.f?"CHAIN":"DEVICE CHAIN",x+14,y+8,14,muted,true);
        const float trackRoom=width-(overflow?625.f:535.f);
        if(trackRoom>36) label(t.name,x+128,y+7,16,color(s.row),true,std::min(165.f,trackRoom));
        if(overflow) {
            const auto range=num(s.rack+1)+(cols==1?"":"-"+num(s.rack+cols))+" / "+num(count);
            center(range,{w-487,y+3,88,24},14,gold);
            // One segment per device while space permits, then group consecutive slots.
            const float mapW=std::min(236.f,width-808.f);
            if(mapW>=88) {
                const int segments=std::min(count,int(mapW/8));
                const float step=std::min(24.f,mapW/segments);
                for(int z=0;z<segments;++z) {
                    const int first=z*count/segments,last=(z+1)*count/segments;
                    const bool visible=last>s.rack && first<s.rack+cols;
                    const bool adjacent=!visible && last>s.rack-s.rackLead && first<s.rack+cols+s.rackTail;
                    Rect cell{w-496-(segments-z)*step,y+3,step,24};
                    const bool hover=cell.contains(s.mx,s.my);
                    const auto tint=hover?text:visible?gold:adjacent?low:t.devices[first].bypass?edge:muted;
                    box({cell.x+1,y+(visible?7.f:10.f),step-3,visible?16.f:10.f},tint,2);
                    const S name=last==first+1?t.devices[first].name:"Devices "+num(first+1)+" - "+num(last);
                    zone(cell,A::RackScroll,first-s.rack,-1,-1,"Jump to "+name+"   /   Shift + scroll");
                }
            }
        }
        if (s.rack>0) btn({w-194,y+3,30,24},"<",A::RackScroll,-1,false,gold,"Earlier devices   /   Shift + scroll");
        if (s.rack+cols<count) btn({w-160,y+3,30,24},">",A::RackScroll,1,false,gold,"Later devices   /   Shift + scroll");
        btn({w-122,y+3,111,24},"+ Add device",A::BrowseInsert,s.row,false,gold,"Choose a device",-1,-1,14);
        s.rackSlots=cols;
        s.rackArea={x+5,y+32,cardW*cols+s.neighborWidth*(s.rackLead+s.rackTail),foot-y-39};
        const int first=s.rack-s.rackLead,last=std::min(count,s.rack+cols+s.rackTail);
        for(int slot=first;slot<last;++slot){
            const float left=s.rackEdge(slot),size=s.rackEdge(slot+1)-left;
            rackPanel(left+4,y+32,foot-y-39,slot,size-8,full);
        }
        if (s.drag.action==A::RackDrag && s.movingDevice) {
            const int edgeIndex=s.rackBoundary(),source=s.libraryDrag?-2:s.drag.index;
            const bool toLayer=s.layerDrop()>=0;
            const bool valid=!toLayer && edgeIndex>=0 && (s.deviceCopy || (edgeIndex!=source && edgeIndex!=source+1));
            const int dst=edgeIndex-(!s.libraryDrag && !s.deviceCopy && edgeIndex>source?1:0);
            const S note=toLayer?"Add to layer "+num(s.layerDrop()+1):valid?(s.libraryDrag?"Add to slot ":s.deviceCopy?"Copy to slot ":"Move to slot ")+num(dst+1):
                         edgeIndex<0?"Drop on a channel":"Keep current position";
            box({x+1,y+1,width-2,30},raised);
            const auto cue=s.libraryDrag?lilac:s.deviceCopy?mint:gold;
            label(note,x+16,y+7,15,valid?cue:low,true);
            if(source>=0 && source<count) label(t.devices[source].name,x+210,y+7,15,text,true,width-510);
            if(s.libraryDrag) label(s.dragDeviceName,x+184,y+7,15,text,true,width-418);
            label(s.libraryDrag?"Scroll    /    Esc to cancel":"Ctrl to copy    /    Scroll    /    Esc to cancel",
                  w-(s.libraryDrag?200:298),y+8,14,low);
            if(!s.deviceCopy && source>=first && source<last)
                box({s.rackEdge(source)+4,y+32,s.rackEdge(source+1)-s.rackEdge(source)-8,s.rackArea.h},background.withAlpha(154),5);
            if(valid) {
                const float pos=s.rackEdge(edgeIndex);
                box({pos-2,y+32,4,s.rackArea.h},cue,2);
                box({pos-5,y+32,10,4},cue,2);
                box({pos-5,foot-11,10,4},cue,2);
            }
        }
        // Keep insertion targets valid even when Escape and a new click
        // arrive together, before the next frame after a drag.
        if(count>0) {
            for(int slot=first;slot<=last && slot<count;++slot) {
                const float pos=s.rackEdge(slot);
                const Rect gap{pos-4,y+32,8,s.rackArea.h};
                zone(gap,A::BrowseInsert,s.row,slot,-1,"Insert before "+t.devices[slot].name);
                if(gap.contains(s.mx,s.my) && s.drag.action==A::None) {
                    box({pos-1,gap.y,2,gap.h},gold,1);
                    const float iconY=std::clamp(s.my,gap.y+12,gap.y+gap.h-12);
                    c.fillEllipse(pos,iconY,9,9,gold);
                    box({pos-5,iconY-1,10,2},black);
                    box({pos-1,iconY-5,2,10},black);
                }
            }
        }
        if(!count) s.rackArea.w=width-12;
        if (!count) center("Drag a device here from the Library",{x,y+38,width,foot-y-47},17,muted);
    }
    void waveform(const Clip& cl,Rect r,Color col,float first=0,float last=0) {
        if (r.w<2 || r.h<3) return;
        if (cl.mediaId.empty()) {
            int lo=127,hi=0;
            for (auto& n:cl.notes) if(cl.visibleLength(n)>0) {lo=std::min(lo,n.pitch); hi=std::max(hi,n.pitch);}
            for (auto& n:cl.notes) {
                if (cl.visibleLength(n)<=0) continue;
                const float yy=r.y+2+(hi-n.pitch)*(r.h-6)/std::max(1,hi-lo);
                box({r.x+float(n.startQ/cl.lengthQ)*r.w,yy,std::max(2.f,float(cl.visibleLength(n)/cl.lengthQ)*r.w-1),3},col,1);
            }
            return;
        }
        auto it=p.media.find(cl.mediaId);
        if (it==p.media.end() || !it->second) return;
        const auto& m=*it->second;
        const auto frames=m.interleaved.size()/m.channels;
        if (!frames) return;
        const double rate=m.sampleRate*60./p.bpm;
        const double step=cl.lengthQ*rate/r.w;
        const float mid=r.y+r.h*.5f;
        box({r.x,mid,r.w,1},col.withAlpha(100));
        int from=std::max(0,int(std::max(s.timeline.x,first)-r.x));
        const int to=int(std::min(r.w,(last>0?last:w)-r.x));
        for(int j=from;j<to;++j) {
            const auto start=static_cast<size_t>(cl.offsetQ*rate+j*step);
            float peak=0;
            const size_t count=std::max<size_t>(1,size_t(std::ceil(step)));
            for(size_t k=0;k<count;k+=std::max<size_t>(1,count/48)) {
                const auto index=((start+k)%frames)*m.channels;
                for(int side=0;side<2;++side)
                    peak=std::max(peak,std::abs(inputSample(cl.recordedSource,m.interleaved.data()+index,m.channels,side)));
            }
            float len=std::min(1.f,std::sqrt(peak))*r.h*.49f;
            if (len>.45f) box({r.x+j,mid-len,1.f,len*2},col);
        }
    }
#include "ui/LiveTake.inc"
#include "ui/TakeLanes.inc"
#include "ui/ArrangeTools.inc"
    void arrangement() {
        const auto* capture=e.takePreview();
        const float labels=std::clamp(s.headerWidth>0?s.headerWidth:w>=1340?222.f:188.f,180.f,s.maxHeader);
        const float x=side+labels, width=w-x-9, y=head+80;
        const float bottom=deck-(s.panel?8:0);
        s.dock={side,deck,w-side,foot-deck};
        s.headers={side,head,labels,bottom-head};
        auto visible=s.arrangeRows(true);if(!s.automationOpen)visible.pop_back();
        if(s.automationOpen) {
            if (!s.selected()) s.clipAutomation=false;
            if (s.automationParam==2 && !std::any_of(s.track(s.row)->devices.begin(),s.track(s.row)->devices.end(),
                [&](const auto& d){return d.id==s.automationDevice;})) {
                s.automationParam=0;s.automationPoint=-1;
            }
        }
        const bool autoLane=s.automationOpen && std::find(visible.begin(),visible.end(),s.row)!=visible.end();
        const auto order=autoLane?automationLaneOrder(s,s.row):std::vector<S>{};
        const int countLanes=autoLane?std::max(1,int(order.size())):0;
        const float usable=bottom-y;
        const int capacity=std::max(1,int((usable-std::min(usable*.3f,106.f)-1)/68));
        const int fitLanes=std::max(1,std::min(int((usable-53)/68),std::max(2,capacity)));
        s.automationVisible=std::max(1,std::min(countLanes,fitLanes));
        const int extra=std::max(0,countLanes-s.automationVisible);
        if (autoLane) {
            if(!s.automationPins.empty()) s.automationPins=order;
            s.automationFirst=std::clamp(s.automationFirst,0,extra);
            const auto active=std::find(order.begin(),order.end(),automationLaneId(s,s.row));
            if(active!=order.end()) {
                const int pos=int(active-order.begin());
                s.automationFirst=std::clamp(s.automationFirst,std::max(0,pos-s.automationVisible+1),pos);
            }
        }
        s.automationArea={};
        const float single=countLanes==1?std::clamp(usable*.23f,68.f,120.f):
            std::clamp((usable-53)/s.automationVisible,68.f,88.f);
        s.takeArea={};
        const auto* focused=s.track(s.row);
        const bool comp=s.takesOpen && focused && !s.automationOpen && !e.recording() &&
            std::find(visible.begin(),visible.end(),s.row)!=visible.end() &&
            (focused->type==TrackType::Audio || focused->type==TrackType::Midi);
        const int takes=comp?int(focused->takes.size()):0;
        const float strip=usable<143?25:30;
        const float room=std::max(29.f,usable-53-strip);
        s.takeVisible=std::clamp(int(room/(usable<195?36:48)),1,std::max(1,std::min(6,takes)));
        s.takeFirst=std::clamp(s.takeFirst,0,std::max(0,takes-s.takeVisible));
        // Detail lanes use stable parameter/take IDs so paging and folding never move a saved size.
        s.detailSizes.clear();
        const float factor=s.trackHeight>0?s.trackHeight/80.f:1.f;
        float details=0,minimums=0;
        auto detail=[&](S id,float normal,float minimum){
            const float base=normal*factor;
            const float size=s.evenHeights?normal:std::clamp(base*s.laneWeight(id),minimum,480.f);
            s.detailSizes.push_back({std::move(id),size,base,minimum});
            details+=size;minimums+=minimum;
        };
        if(autoLane)for(int j=0;j<s.automationVisible;++j){
            const int k=s.automationFirst+j;
            detail("auto/"+focused->id+"/"+(s.clipAutomation?"clip/":"track/")+
                (k<int(order.size())?order[k]:automationLaneId(s,s.row)),single,68);
        }
        if(comp && takes)for(int j=0;j<s.takeVisible;++j)
            detail("take/"+focused->id+"/"+focused->takes[takes-1-s.takeFirst-j].id,60,29);
        const float available=std::max(0.f,usable-53-(comp?strip:0));
        if(details>available){
            float remain=available;
            // Restrict only displayed sizes. Neither clipping nor a smaller window changes saved ratios.
            for(auto& item:s.detailSizes){
                item.height=available<=minimums?item.minimum*available/minimums:
                    item.minimum+(item.height-item.minimum)*(available-minimums)/(details-minimums);
                remain-=item.height;
            }
            details=available-remain;
        }
        const float laneH=details+(comp?strip:0);
        const float space=std::max(1.f,usable-laneH);
        const int count=int(visible.size());
        const int initial=std::clamp(int(space/(space<144?53.f:72.f)),1,std::max(1,count));
        s.layoutBase=s.trackHeight>0?s.trackHeight:std::min(96.f,std::floor(space/initial));
        const float even=std::clamp(space/std::max(1,count),53.f,640.f);
        s.currentRowHeight=s.evenHeights?even:s.layoutBase;
        const float limit=std::min(space,640.f);
        auto heightAt=[&](int k){
            const auto& id=s.track(visible[k])->id;
            return std::min(limit,s.evenHeights?even:std::max(53.f,s.layoutBase*s.laneWeight("track/"+id)));
        };
        // Greedily pack complete rows from the requested first track, with a bottom-aligned last page.
        auto pageStart=[&](int last){
            float used=0;int k=last;
            while(k>=0 && used+heightAt(k)<=space+.01f){used+=heightAt(k);--k;}
            return std::max(0,k+1);
        };
        s.first=std::clamp(s.first,0,pageStart(count-1));
        if(s.revealTrack){
            auto it=std::find(visible.begin(),visible.end(),s.row);
            if(it!=visible.end()){
                int pos=int(it-visible.begin());s.first=std::clamp(s.first,pageStart(pos),pos);
            }
            s.revealTrack=false;
        }
        int n=0;float used=0;
        while(s.first+n<count && used+heightAt(s.first+n)<=space+.01f){used+=heightAt(s.first+n);++n;}
        s.rowsVisible=std::max(n,1);
        s.timeline={x,y,width,bottom-y};
        auto at=[&](double q){return x+float((q-s.left)/s.span)*width;};
        box({side,head,w-side,35},rgb(0x1e2026));
        float tx=side+9;
        auto tool=[&](S title,float len,A a,int arg=-1,S hint={}) {
            btn({tx,head+5,len,25},title,a,arg,false,gold,hint,-1,-1,14); tx+=len+4;
        };
        if (s.automationOpen) {
            const float bw=(labels-24)/3;
            btn({side+8,head+5,bw,25},s.clipAutomation?"Clip":"Track",A::ToggleClipAutomation,-1,s.clipAutomation,gold,
                "Switch between track and selected clip automation",-1,-1,14);
            btn({side+12+bw,head+5,bw,25},"Draw",A::ToggleDraw,-1,s.automationDraw,mint,
                "Draw an envelope   /   B   /   Alt+drag a segment to bend",-1,-1,14);
            btn({side+16+2*bw,head+5,bw,25},"Clear",A::ClearAutomation,-1,false,coral,"Clear this lane   /   Ctrl+Z to undo",-1,-1,14);
        } else {tool("+ Audio",66,A::AudioTrack); tool("+ MIDI",60,A::MidiTrack);}
        tx=side+labels+2;
        const bool compact=width<690,tight=width<565;
        if (autoLane) {
            tool("+ Lane",tight?58:64,A::AddLane,-1,"Add a lane   /   Gain, pan or a device control");
            tool(tight?"Used":"Show used",tight?48:84,A::ShowUsedLanes,-1,"Show all recorded and drawn envelopes on this track or clip");
            if(extra) {
                tool("<",23,A::ScrollLanes,-1,"Previous lane");
                center(num(s.automationFirst+1)+"-"+num(s.automationFirst+s.automationVisible)+" / "+num(countLanes),
                    {tx,head+5,tight?49.f:62.f,25},tight?11:12,low);
                tx+=tight?51:65;
                tool(">",23,A::ScrollLanes,1,"Next lane");
            } else {
                label(num(countLanes)+(countLanes==1?" lane":" lanes"),tx+7,head+10,14,low,true);
                tx+=71;
            }
        }
        // Leave the edit and navigation groups separate, even with a wide
        // library, expanded track labels and paged automation lanes.
        const bool arrows=width>=752;
        const auto grid=s.arrangeGrid();
        const float gridW=compact?102:122,zoomW=compact?27:31,fitW=compact?46:54;
        const float focusW=compact?27:56,backW=compact?27:48;
        const float toolsEnd=w-9-(gridW+zoomW*2+fitW+focusW+backW+5*4+(arrows?64:0));
        if (!autoLane || tx+(compact?250:324)<=toolsEnd) {
        tool("Split",46,A::Split,-1,"Split range or clip   /   Ctrl+E");
        tool(compact?"Dup":"Duplicate",tight?38:compact?43:79,A::Duplicate,-1,"Duplicate selected clip   /   Ctrl+D");
        tool(tight?"Del":"Delete",tight?35:57,A::Delete);
        tool(compact?"Loop":s.timeSelection.active()?"Loop time":s.clipSelection.size()>1?"Loop set":"Loop clip",compact?46:77,A::LoopClip,-1,"Loop the selection   /   Ctrl+L");
        tool("All",38,A::LoopAll,-1,"Reset loop to full song");
        }
        if (tx+105<=toolsEnd && (s.scene>=0 || !s.slots.empty() || !s.queuedSlots.empty())) tool("End session",100,A::Back);
        tx=toolsEnd;
        const float modeW=compact?42:51;
        btn({tx,head+5,modeW,25},grid.adaptive?"Auto":"Fixed",A::Grid,5,grid.adaptive,mint,
            "Adaptive or fixed grid   /   Ctrl+5   /   Ctrl+1 narrower, Ctrl+2 wider",-1,-1,compact?12:14);
        btn({tx+modeW+3,head+5,gridW-modeW-3,25},grid.label(),A::Grid,-1,false,gold,
            "Cycle grid   /   G     Triplets   /   Ctrl+3     Snap   /   Ctrl+4",-1,-1,compact?12:14);
        tx+=gridW+4;
        if(arrows) {tool("<",28,A::Scroll,-1,"Scroll earlier"); tool(">",28,A::Scroll,1,"Scroll later");}
        tool("-",zoomW,A::Zoom,-1,"Zoom out"); tool("+",zoomW,A::Zoom,1,"Zoom in");
        const float pairW=(fitW-4)*.5f;
        btn({tx,head+5,pairW,25},"H",A::OptimizeHeight,-1,s.evenHeights,gold,
            "H   /   Fit heights or restore   /   Double-click resets all heights",-1,-1,14);
        btn({tx+pairW+4,head+5,pairW,25},"W",A::OptimizeWidth,-1,s.fitWidth,gold,
            "W   /   Fit song or restore previous zoom",-1,-1,14);
        tx+=fitW+4;
        tool(compact?"Z":"Focus",focusW,A::FocusClips,-1,
             s.clipSelection.empty() && p.loop?"Zoom to the loop   /   Z":"Zoom to selected clips   /   Z");
        tool(compact?"X":"Back",backW,A::ZoomBack,-1,"Restore the previous zoom   /   X");
        box({side,head+35,labels-1,45},desk);
        editTools(labels,int(visible.size())>n);
        box({x,head+35,width,45},rgb(0x16181d));
        c.glass({x,head+35,width,44},2,.34f);
        zone({x,head+35,width,45},A::Seek,-1,-1,-1,"Drag down to zoom in, up to zoom out   /   Drag sideways to pan   /   Click to seek   /   Double-click to frame");
        box({x,y,width,bottom-y},rgb(0x111318));
        const bool holdingRuler=s.drag.action==A::Seek && s.drag.sub==1;
        const bool hoverRuler=s.drag.action==A::None && Rect{x,y-21,width,21}.contains(s.mx,s.my);
        const bool rulerHot=holdingRuler || hoverRuler;
        box({x,y-21,width,21},rulerHot?gold.withAlpha(17):whiteGlass(6));
        box({x,y-21,width,1},rulerHot?gold.withAlpha(84):whiteGlass(22));
        // Full-height rules are the actual snap lattice. Other musical
        // landmarks live only in the ruler when the grid is coarser.
        grid.ticks(s.left,s.left+s.span,[&](double q,ArrangeGrid::Rank rank){
            const float gx=std::round(at(q));
            const float top=y-(rank==ArrangeGrid::Bar?19:rank==ArrangeGrid::Beat?11:rank==ArrangeGrid::Division?6:3);
            const int a=rank==ArrangeGrid::Bar?53:rank==ArrangeGrid::Beat?35:rank==ArrangeGrid::Division?24:15;
            box({gx,top,1,bottom-top},whiteGlass(grid.enabled?a:a*2/3));
        });
        double stride=grid.bar;
        while(stride*grid.pixels<48 && stride<grid.bar*1048576.)stride*=2;
        if(grid.beat*grid.pixels>=65)stride=grid.beat;
        // At high zoom, label subdivisions as fractions of the current
        // beat. No repeated sixteenth labels for finer steps.
        int fractions=1;
        if(grid.unit()<grid.beat && ArrangeGrid::multiple(grid.beat,grid.unit())) {
            int per=int(std::round(grid.beat/grid.unit()));
            for(int n=per;n>1;n/=2)if(per%n==0 && grid.beat*grid.pixels/n>=104){
                fractions=n;stride=grid.beat/n;break;
            }
        }
        for(auto i=std::int64_t(std::ceil(s.left/stride-1.e-8));i*stride<s.left+s.span;++i) {
            const double q=i*stride;
            const auto beatIndex=std::int64_t(std::floor(q/grid.beat+1.e-8));
            const auto beats=std::max(1,p.numerator);
            const bool major=ArrangeGrid::multiple(q,grid.bar);
            const float gx=std::round(at(q));
            S mark=std::to_string(1+beatIndex/beats);
            if(!major)mark+="."+std::to_string(1+beatIndex%beats);
            if(i%fractions)mark+=" +"+std::to_string(i%fractions)+"/"+std::to_string(fractions);
            box({gx,y-17,1,17},whiteGlass(major?68:33));
            if(gx+8+c.textWidth(mark,13,major)<x+width-23)
                label(mark,gx+4,y-20,13,major?text:low,major);
        }
        // Keep the magnifier in the beat strip, away from marker and loop handles.
        const float lensRight=x+width;
        box({lensRight-23,y-20,23,20},rulerHot?rgb(0x383735):rgb(0x24272d));
        box({lensRight-23,y-18,1,16},whiteGlass(28));
        drawZoomLens(c,lensRight-13.3f,y-11.5f,4.75f,rulerHot?gold:low,1.45f);
        if(holdingRuler || hoverRuler){
            float focus=holdingRuler && s.rulerMode==Studio::RulerMode::Zoom?
                at(s.rulerLeft+(s.drag.plot.x-x)*s.rulerSpan/width):s.mx;
            if(focus>=x && focus<lensRight) {
                box({std::floor(focus),y-19,1,19},gold.withAlpha(186));
                box({std::clamp(focus-3,x,lensRight-6),y-2,6,2},gold,1);
            }
        }
        const bool loopDrag=(s.drag.action==A::Seek || s.drag.action==A::PunchFlag) && s.swipeEnd>s.swipeStart;
        const float loopL=at(loopDrag?s.swipeStart:p.loopStart),loopR=at(loopDrag?s.swipeEnd:p.loopEnd);
        const bool loopOn=p.loop || loopDrag;
        const auto loopInk=p.punchIn || p.punchOut?coral:loopOn?gold:low;
        float l0=std::max(x,loopL),r0=std::min(x+width,loopR);
        if(r0>l0) {
            if(loopOn)box({l0,y,r0-l0,bottom-y},loopInk.withAlpha(10));
            box({l0,head+35,r0-l0,5},loopInk.withAlpha(loopOn?118:50),1);
            box({l0,head+35,r0-l0,1.5f},loopInk.withAlpha(loopOn?240:100));
            const float grip=std::min(14.f,(loopR-loopL)*.5f);
            for(int k:{0,1}) {
                float xx=k?loopR-grip:loopL;
                if(xx<x || xx+grip>x+width+.1f)continue;
                Rect handle{xx,head+35,grip,8};
                box(handle,handle.contains(s.mx,s.my)?text:loopInk.withAlpha(loopOn?255:165),2);
                if(grip>9)for(int i:{-2,1})box({xx+grip*.5f+i,head+37,1,4},black.withAlpha(177));
                if(!e.recording())zone(handle,A::PunchFlag,k,-1,-1,"Resize loop boundary   /   Shift or Alt ignores grid");
            }
        }
        markerLabels(at,x,x+width,y-37,y-21,false,false);
        zone({x,y-21,width,21},A::Seek,-1,-1,1,
             "Drag down to zoom in, up to zoom out   /   Left and right to scroll   /   Double-click to frame");
        std::vector<Target> grips;
        auto separator=[&](int r,float bottomY,const Studio::LaneSize& lane,float maxH){
            Rect stripBox{side+2,bottomY-3,w-side-11,6};
            Target grip{stripBox,A::TrackHeight,r,-1,-1,"Drag to resize this lane   /   Double-click to reset   /   Alt + wheel scales all"};
            grip.laneId=lane.id;
            grip.plot={std::min(lane.minimum,maxH),maxH,lane.base,lane.height};
            grips.push_back(std::move(grip));
        };
        float nextRow=y;
        for(int a=0;a<n;++a) {
            const int i=visible[a+s.first];
            auto& t=*s.track(i);
            const auto col=color(i); bool on=i==s.row;
            const float ry=nextRow,rh=heightAt(a+s.first);
            nextRow+=rh;
            separator(i,nextRow,{"track/"+t.id,rh,s.layoutBase,53},limit);
            if(on && (autoLane || comp)){
                nextRow+=laneH;
                float end=ry+rh+(comp?strip:0);
                for(const auto& detail:s.detailSizes) {
                    end+=detail.height;
                    separator(i,end,detail,std::max(detail.minimum,std::min(480.f,available-minimums+detail.minimum)));
                }
            }
            const bool group=t.type==TrackType::Group;
            const bool selectedHeader=s.trackSelection.contains(t.id) || (on && s.focus==Studio::Focus::Track);
            const float indent=std::min(4,s.groupDepth(i))*6.f;
            const int linked=s.linkNumber(i);
            const bool sameLink=linked && focused && t.editLink==focused->editLink;
            box({side,ry,labels-1,rh-1},on || selectedHeader?rgb(0x30343c):desk);
            if(group) box({side,ry,labels-1,rh-1},col.withAlpha(32));
            if(sameLink) box({side,ry,labels-1,rh-1},lilac.withAlpha(21));
            if(selectedHeader) box({side,ry,labels-1,rh-1},gold.withAlpha(18));
            if(on && !selectedHeader)box({side+5,ry+2,labels-12,1},col.withAlpha(90));
            // Stop lighting at the track header boundary. The grid stays unshaded.
            c.glass({side,ry,labels-1,rh-1},0,on?.55f:.38f);
            box({side+3,ry,labels-5,1},whiteGlass(on?29:16));
            box({side+3,ry+rh-2,labels-5,1},Color{0,0,0,51});
            for(float j=0;j<indent;j+=6) box({side+j,ry,2,rh},mint.withAlpha(105));
            box({side+indent,ry,3,rh-1},selectedHeader?gold:col);
            if(on || selectedHeader) box({x,ry,width,rh-1},col.withAlpha(15));
            box({x,ry+rh-1,width,1},edge);
            zone({side,ry,labels,rh},A::Track,i,-1,-1,"Select "+t.name+"   /   Ctrl-click adds tracks   /   Shift-click selects a range");
            if(group) {
                Rect fold{side+indent+6,ry+4,23,19};
                const auto chevron=fold.contains(s.mx,s.my)?text:mint;
                if(t.folded) {
                    c.line(fold.x+9,ry+9,fold.x+14,ry+13,chevron,1.8f);
                    c.line(fold.x+14,ry+13,fold.x+9,ry+17,chevron,1.8f);
                } else {
                    c.line(fold.x+6,ry+11,fold.x+11,ry+15,chevron,1.8f);
                    c.line(fold.x+11,ry+15,fold.x+16,ry+11,chevron,1.8f);
                }
                zone(fold,A::FoldGroup,i,-1,-1,t.folded?"Expand group":"Fold group   /   Audio keeps playing");
                center(num(s.groupSize(i))+" in",{x-64,ry+4,44,19},12,mint);
            } else if(linked) {
                const Rect tag{side+indent+6,ry+4,25,19};
                box(tag,lilac.withAlpha(sameLink?215:55),3);
                center("L"+num(linked),tag,11,sameLink?black:lilac);
            } else label((i<9?"0":"")+num(i+1),side+indent+10,ry+(rh<67?0:6),13,col,true);
            const bool badge=(t.takeLanesEnabled || !t.takes.empty() || (on && s.takesOpen)) && !e.recording() && !(on && s.renaming) && (on || !t.takes.empty()) &&
                (t.type==TrackType::Audio || t.type==TrackType::Midi);
            const float badgeW=t.takes.empty()?47.f:59.f;
            label(on&&s.renaming&&!s.editingPan&&!s.renameClip?s.renameText+"|":t.name,side+35+indent,ry+(rh<67?0:4),rh<67?12:17,on&&s.renaming?gold:text,true,
                  labels-58-indent-(badge?badgeW:group?45.f:0.f));
            if(badge) btn({x-18-badgeW,ry+(rh<67?0:4),badgeW,rh<67?13.f:19.f},t.takes.empty()?"Takes":"Takes "+num(t.takes.size()),
                A::ToggleTakes,i,comp && on,mint,"Show or hide take lanes   /   Ctrl+Alt+U",-1,-1,11);
            arrangeStrip(i,side,ry,labels,rh,col);
            meter({x-13,ry+6,6,rh-12},t);
            zone({x,ry,width,rh-1},A::Lane,i,-1,-1,s.noteLane(t)?"Drag to select clips   /   Double-click for a MIDI clip":"Drag to select clips   /   Shift adds   /   Click to seek");
            c.clip({x,ry,width,rh-1});
            if(group) groupOverview(i,{x,ry,width,rh-1});
            for (int j=0;j<int(t.clips.size());++j) {
                const auto& clip=s.paintClip(i,j,t.clips[j]); float l=at(clip.startQ), r=at(clip.startQ+clip.lengthQ);
                if(r<x || l>x+width) continue;
                bool chosen=s.preview.active && s.drag.action==A::Lane ?
                    s.preview.marquee.contains({i,j}):s.selectedClip(i,j);
                Rect tile{l+1,ry+3,std::max(2.f,r-l-2),rh-7};
                box(tile,background,4);
                const bool hot=tile.contains(s.mx,s.my);
                box(tile,col.withAlpha(chosen?100:hot?72:54),4);
                box({tile.x,tile.y,tile.w,18},col.withAlpha(chosen?255:hot?232:211),3);
                if(tile.w>6) {
                    box({tile.x,tile.y+18,tile.w,1},Color{0,0,0,104});
                }
                const bool overrideActive=tile.w>44 && std::any_of(clip.automation.begin(),clip.automation.end(),
                    [](const auto& lane){return lane.enabled && !lane.points.empty();});
                const float nameOffset=clip.linkIn.peer.empty()?0.f:float(clip.fadeInQ/s.span)*width;
                // Follow the visible portion of long clips during horizontal scroll.
                const float titleX=std::max(x,tile.x+nameOffset)+8;
                const float titleEnd=std::min(tile.x+tile.w-(overrideActive?21.f:7.f),x+width-4);
                if(titleEnd-titleX>16)
                    c.clipTitle(s.renaming && s.renameClip && &clip==s.selected()?s.renameText+"|":clip.name,{titleX,tile.y,titleEnd-titleX,18},black);
                if(overrideActive) c.fillEllipse(tile.x+tile.w-10,tile.y+9,3,3,black);
                // Carry the same rules through opaque clips underneath their
                // audio and notes. Keep the title and edge grips clean.
                if(tile.h>24 && tile.w>7) {
                    grid.ticks(std::max(s.left,clip.startQ),std::min(s.left+s.span,clip.startQ+clip.lengthQ),
                        [&](double q,ArrangeGrid::Rank rank){
                            const float gx=std::round(at(q));
                            if(gx>tile.x+2 && gx<tile.x+tile.w-2)
                                box({gx,tile.y+20,1,tile.h-22},whiteGlass((grid.enabled?12:7)+int(rank)*7));
                        });
                }
                waveform(clip,{tile.x+1,tile.y+21,tile.w-2,tile.h-24},chosen?text:col);
                if(clip.disabled) {
                    box(tile,black.withAlpha(160),4);
                    if(tile.w>40)label("OFF",tile.x+5,tile.y+1,13,text,true);
                }
                if(chosen) c.strokeRect(tile,s.clipSelection.size()>1?gold:text,1.4f);
                float a0=std::max(x,l),a1=std::min(w-9,r);
                zone({a0,ry+2,a1-a0,rh-4},A::MoveClip,i,j,-1,"Move by grid steps   /   Alt frees timing   /   Ctrl copies   /   Lower third selects time");
                if(a1-a0>=2) {
                    const float grab=std::min(10.f,(a1-a0)*.32f);
                    auto edgeGrip=[&](bool start){
                        const float edgeX=start?l:r;
                        if(edgeX<x || edgeX>x+width)return;
                        Rect b{start?l:r-grab,ry+1,grab,rh-2};
                        const bool held=s.drag.action==A::Trim && s.drag.row==i && s.drag.index==j &&
                                        (s.drag.sub==1)==start;
                        const bool hover=b.contains(s.mx,s.my) && s.drag.action==A::None;
                        zone(b,A::Trim,i,j,start?1:-1,start?"Trim left edge   /   Shift for free timing   /   Ctrl to overlap":"Trim right edge   /   Shift for free timing   /   Ctrl to overlap");
                        if(held||hover)box({start?l:r-2,ry+3,2,rh-7},gold);
                        if((chosen||hover||held)&&grab>=4) {
                            const float gx=start?l+grab*.45f:r-grab*.45f;
                            box({gx-2,ry+rh*.56f-8,5,16},black.withAlpha(180),2);
                            box({gx,ry+rh*.56f-5,1.5f,10},hover||held?gold:text,1);
                        }
                    };
                    // Keep a body on very short clips. A cropped viewport edge is never a start.
                    const float lead=std::min(16.f,(a1-a0-2*grab)*.38f);
                    if(l>=x && lead>=4 && s.step()>0) {
                        Rect b{l+grab,ry+2,lead,(rh-4)*.69f};
                        zone(b,A::MoveClip,i,j,1,"Align start to grid   /   Drag farther inside to retain offset   /   Alt frees timing");
                        if(b.contains(s.mx,s.my) && !s.altDown && s.drag.action==A::None) {
                            box({b.x+1,b.y+2,2,b.h-4},gold);
                            box({b.x+1,b.y+2,lead-2,2},gold);
                        }
                    }
                    edgeGrip(false);edgeGrip(true);
                }
                if(!clip.mediaId.empty() && tile.w>18) {
                    const bool visibleHandles=chosen || tile.contains(s.mx,s.my);
                    const float top=tile.y+20;
                    auto fade=[&](double length,bool incoming) {
                        float end=at(incoming?clip.startQ+length:clip.startQ+clip.lengthQ-length);
                        if (end<a0-1 || end>a1+1 || a1-a0<22) return;
                        if(!(incoming?clip.linkIn:clip.linkOut).peer.empty())return;
                        float grip=std::clamp(end,a0+10,a1-10);
                        float gy=top+4;
                        if (!incoming && (a1-a0<33 || (r-l)*(clip.lengthQ-clip.fadeInQ-clip.fadeOutQ)/clip.lengthQ<13))
                            gy+=12;
                        Rect handle{grip-6,gy-6,12,12};
                        box({grip-5,gy-5,10,10},black,2);
                        box({grip-3,gy-3,6,6},handle.contains(s.mx,s.my)?gold:text.withAlpha(visibleHandles || s.fadeReveal?255:168),1);
                        zone(handle,incoming?A::FadeIn:A::FadeOut,i,j,-1,
                             S(incoming?"Fade in   ":"Fade out   ")+num(length*60000/p.bpm,1)+" ms   /   Drag in to fade, across a cut to crossfade   /   Double-click resets");
                    };
                    fade(clip.fadeInQ,true);
                    fade(clip.fadeOutQ,false);
                }
            }
            // Exact boundaries win over an adjoining clip body, irrespective of vector order.
            // Leave the top fade controls and crossfade handles accessible.
            for(int j=0;j<int(t.clips.size());++j) {
                const auto& cl=s.paintClip(i,j,t.clips[j]);
                const float length=float(cl.lengthQ*width/s.span);
                for(bool start:{true,false}) {
                    const float px=at(cl.startQ+(start?0.:cl.lengthQ));
                    if(px<x || px>x+width || length<2)continue;
                    const float grab=std::min(5.f,length*.3f);
                    zone({start?px:px-grab,ry+1,grab,rh-2},A::Trim,i,j,start?1:-1,
                        "Trim or roll a shared split   /   Shift for free timing   /   Ctrl for overlap");
                }
            }
            // Both sides must remain legible where one clip covers another.
            for(int j=0;j<int(t.clips.size());++j) {
                const auto& cl=s.paintClip(i,j,t.clips[j]);
                if(!cl.fadeInQ && !cl.fadeOutQ) continue;
                const float y0=ry+23, tall=rh-30;
                auto curve=[&](double from,double duration,bool incoming) {
                    float start=at(from),finish=at(from+duration);
                    if(finish<x || start>w || finish-start<1) return;
                    const bool equal=incoming?cl.powerIn:cl.powerOut;
                    const float bend=incoming?cl.bendIn:cl.bendOut;
                    const auto ink=incoming?mint:gold;
                    const float first=std::max(x,start),last=std::min(w-9,finish);
                    auto gain=[&](float xx) {
                        float t=std::clamp((xx-start)/(finish-start),0.f,1.f);
                        t=automationShape(incoming?t:1.f-t,bend);
                        return equal?std::sin(t*1.57079633f):t;
                    };
                    // Shade the part above the gain line. Bound geometry by
                    // visible pixels, including very long fades at high zoom.
                    const int steps=std::clamp(int(std::ceil(last-first)),1,224);
                    float px=first,py=y0+tall*(1-gain(px));
                    for(int k=1;k<=steps;++k) {
                        float xx=first+(last-first)*k/steps;
                        float yy=y0+tall*(1-gain(xx));
                        box({px,y0,xx-px+.15f,std::max(0.f,(yy+py)*.5f-y0)},black.withAlpha(equal?68:98));
                        if(k==steps || xx-px>=1)c.line(px,py,xx,yy,black,3.4f);
                        px=xx;py=yy;
                    }
                    px=first;py=y0+tall*(1-gain(px));
                    for(int k=1;k<=36;++k) {
                        float xx=first+(last-first)*k/36.f;
                        float yy=y0+tall*(1-gain(xx));
                        c.line(px,py,xx,yy,ink,1.8f);px=xx;py=yy;
                    }
                    if(finish-start>=30 && (s.fadeReveal || s.selectedClip(i,j) || (s.my>=ry && s.my<=ry+rh))) {
                        const float gx=start+(finish-start)*(equal?(incoming?.38f:.62f):.5f);
                        const float gy=y0+tall*(1-gain(gx));
                        if(gx>=x+6 && gx<w-14) {
                            Rect grip{gx-5,gy-5,10,10};
                            c.fillEllipse(gx,gy,4.5f,4.5f,black);
                            c.fillEllipse(gx,gy,3,3,grip.contains(s.mx,s.my)?text:ink);
                            zone(grip,incoming?A::FadeIn:A::FadeOut,i,j,2,"Drag vertically to bend the fade   /   Double-click to reset");
                        }
                    }
                };
                if(cl.fadeInQ>0)curve(cl.startQ,cl.fadeInQ,true);
                if(cl.fadeOutQ>0)curve(cl.startQ+cl.lengthQ-cl.fadeOutQ,cl.fadeOutQ,false);
                if(!cl.linkOut.peer.empty()) {
                    const float end=at(cl.startQ+cl.lengthQ);
                    const float start=at(cl.startQ+cl.lengthQ-cl.fadeOutQ);
                    // Keep the outgoing edge accessible under the later clip.
                    if(end>=x+8 && end<=w-9 && end-start>=10) {
                        box({end-3,ry+rh-17,2,11},gold,1);
                        zone({end-7,ry+rh-20,9,17},A::Trim,i,j,-1,"Trim linked crossfade");
                    }
                    const float room=std::min(end,w-9)-std::max(start,x);
                    if(room>=25 && (s.selectedClip(i,j) || (s.mx>=start && s.mx<=end && s.my>=ry && s.my<ry+rh))) {
                        const float len=room>=90?78.f:19.f;
                        Rect tag{std::max(start,x)+(room-len)*.5f,ry+4,len,16};
                        box(tag,black,3);
                        center(len>20?"X  "+num(cl.fadeOutQ*60000/p.bpm)+" ms":"X",tag,12,
                               tag.contains(s.mx,s.my)?gold:mint);
                        zone(tag,A::Crossfade,i,j,-1,"Select linked clips   /   Ctrl+Alt+F to unlink");
                    }
                }
            }
            if(capture && t.arm) liveTake(t,*capture,{x,ry,width,rh});
            c.resetClip();
            if(comp && on) takeLanes(t,x,ry+rh,width,laneH,strip);
            if(autoLane && on) {
                s.automationArea={side,ry+rh,w-side-9,laneH};
                paintAutomationStack(c,s,i,{side,ry+rh,labels-1,laneH},{x,ry+rh,width,laneH},col,s.automationVisible);
            }
        }
        if (!n) center("Import a WAV or add a MIDI track to get started",{x,y,width,150},19,low);
        if(s.timeSelection.active() && !s.preview.active){
            auto& range=s.timeSelection;
            const float l=std::max(x,at(range.first)),r=std::min(x+width,at(range.end));
            if(r>l) {
                for(auto& h:s.targets)if(h.action==A::Lane && h.row>=range.row1 && h.row<=range.row2){
                    box({l,h.box.y,r-l,h.box.h},mint.withAlpha(48));
                    box({l,h.box.y,1,h.box.h},mint);box({r-1,h.box.y,1,h.box.h},mint);
                }
                box({l,y-3,r-l,3},mint);
            }
        }
        if(s.preview.active) {
            // Resolve against this frame's lane rectangles, including the automation stack.
            s.previewArrangement();
            const auto& v=s.preview;
            const bool marquee=s.drag.action==A::Lane;
            const auto tint=marquee?gold:!v.valid?coral:v.copy?mint:gold;
            c.clip(s.timeline);
            if(marquee) {
                box(v.bounds,gold.withAlpha(24));
                c.strokeRect(v.bounds,gold,1.5f);
            } else if(v.valid) {
                for(const auto& h:s.targets) {
                    if(h.action!=A::Lane) continue;
                    auto origin=std::find_if(v.destinations.begin(),v.destinations.end(),[&](auto& pair){return pair.second==h.row;});
                    if(origin==v.destinations.end()) continue;
                    const int source=origin->first;
                    for(auto it=s.clipSelection.lower_bound({source,0});it!=s.clipSelection.end() && it->first==source;++it) {
                        const auto& item=s.track(source)->clips[it->second];
                        float l=at(item.startQ+v.beats),r=at(item.startQ+v.beats+item.lengthQ);
                        if(l>x+width || r<x) continue;
                        Rect ghost{l+1,h.box.y+3,std::max(2.f,r-l-2),h.box.h-6};
                        box(ghost,background.withAlpha(218),3);
                        box(ghost,tint.withAlpha(68),3);
                        if(ghost.w>18) waveform(item,{ghost.x+1,ghost.y+19,ghost.w-2,ghost.h-21},tint);
                        if(ghost.w>34) label(item.name,ghost.x+6,ghost.y+2,13,tint,true,ghost.w-12);
                        c.strokeRect(ghost,tint,1.7f);
                    }
                }
            }
            S tip=v.message;
            if(!marquee && v.valid) tip+="   /   "+position(s.selected()->startQ+v.beats,p);
            float len=std::min({width-6,360.f,30.f+float(tip.size())*8.f});
            Rect badge{std::clamp(s.mx+14,x+2,x+width-len-2),std::clamp(s.my-37,y+2,bottom-29),len,26};
            box(badge,black,4);
            box({badge.x,badge.y+4,3,18},tint,1);
            label(tip,badge.x+10,badge.y+5,14,tint,true,badge.w-16);
            c.resetClip();
        }
        punchGuides(y,bottom);
        if(loopDrag) {
            const float l=std::max(x,at(s.swipeStart)),r=std::min(w-9,at(s.swipeEnd));
            box({l,head+35,r-l,bottom-head-35},gold.withAlpha(28));
            for(float edgeX:{l,r}) box({edgeX,head+35,1,bottom-head-35},gold);
            const float wx=std::clamp(l+5,x,w-260.f);
            box({wx,y+4,245,24},black,3);
            label("Loop   "+position(s.swipeStart,p)+"   -   "+position(s.swipeEnd,p),wx+8,y+8,13,gold,true);
        }
        float px=at(e.playhead());
        if (px>=x && px<=w-9) {
            glowLine(px,y-22,bottom-y+22);
            for(int z=0;z<7;++z) box({px-6+z,y-22+z,float(14-2*z),1},gold);
        }
        if(s.panel==1) rack(side,deck,foot-deck>=448);
        if(s.panel==2) dockMixer();
        if(s.panel==3) {
            if(s.voice.active && s.selected() && !s.selected()->mediaId.empty()) vocalPanel();
            else piano(deck,true);
        }
        if(s.panel==4) guitarPanel();
        if(s.panel) divider({side,bottom,w-side,8},A::PanelResize,false,"Resize lower panel");
        divider({x-4,head+35,8,bottom-head-35},A::HeaderResize,true,"Resize track headers");
        for(auto& grip:grips) {
            const bool active=s.drag.action==A::TrackHeight && s.drag.laneId==grip.laneId;
            if(active || (s.drag.action==A::None && grip.box.contains(s.mx,s.my))){
                box(grip.box,gold.withAlpha(active?44:24));
                box({grip.box.x,grip.box.y+2,grip.box.w,2},gold.withAlpha(active?235:155));
            }
            s.targets.push_back(std::move(grip));
        }

    }
    #include "ui/DevicePickers.inc"
    #include "ui/Export.inc"
    #include "ui/PluginBrowser.inc"
    void presetPicker() {
        auto* device=e.device(s.presetDevice);
        if (!device) { s.picking=false; return; }
        const auto& bank=factoryPresets(device->type);
        const int active=matchingPreset(*device);
        const auto* slots=device->type=="arc"?&arcBankSlots(s.rackBank):nullptr;
        const int count=slots?int(slots->size()):int(bank.size());
        const int rows=(count+1)/2;
        constexpr int columns=5;
        const int extra=slots?int((arcBankNames.size()-1)/columns)*28:0;
        const float width=508,height=142+extra+rows*40,x=(w-width)/2,y=(h-height)/2;
        s.targets.clear();
        box({0,0,w,h},black.withAlpha(150));
        zone({0,0,w,h},A::BrowseInsert,-1,-1,-1,"Close presets");
        c.dropShadow({x,y+7,width,height},9,14,{0,0,0,205});
        box({x-1,y-1,width+2,height+2},rgb(0x535e6d),9);
        box({x,y,width,height},{28,32,40,250},8);
        box({x+1,y+1,width-2,44},whiteGlass(12),7);
        box({x+7,y,width-14,1},whiteGlass(72));
        label(deviceDisplayName(device->type),x+17,y+11,19,text,true);
        if(slots) {
            const float step=(width-28)/columns;
            for(int i=0;i<int(arcBankNames.size());++i)
                btn({x+16+(i%columns)*step,y+48+(i/columns)*28,step-4,25},arcBankNames[i],A::PresetBank,i,i==s.rackBank,mint);
        } else label("FACTORY PRESETS",x+17,y+54,14,mint,true);
        btn({x+width-43,y+9,30,27},"x",A::BrowseInsert,-1,false,low,"Close   /   Esc");
        for (int slot=0;slot<count;++slot) {
            const int i=slots?(*slots)[slot]:slot;
            Rect r{x+16+(slot%2)*242.f,y+78+extra+(slot/2)*40.f,234,33};
            const bool selected=i==active;
            box(r,selected?gold:r.contains(s.mx,s.my)?edge:raised,4);
            label(num(i+1),r.x+10,r.y+8,14,selected?black:muted,true);
            label(bank[i].name,r.x+38,r.y+7,16,selected?black:text,true,r.w-44);
            zone(r,A::ApplyPreset,-1,-1,i,"Load "+bank[i].name);
        }
        box({x+16,y+height-58,width-32,1},edge);
        btn({x+16,y+height-44,234,29},"Load preset...",A::LoadPreset);
        btn({x+258,y+height-44,234,29},"Save preset...",A::SavePreset);
    }
    #include "ui/AudioPanel.inc"
    void settings() {
        if(s.audioPanel.open) {audioSettingsPanel();return;}
        if(s.scope.settings) {meteringSettings();return;}
        constexpr float height=570;
        const float x=std::floor((w-518)/2);
        float y=std::floor((h-height)/2);
        s.targets.clear();
        box({0,0,w,h},black.withAlpha(112));
        for (Rect outside:{Rect{0,0,w,y},Rect{0,y+height,w,h-y-height},Rect{0,y,x,height},Rect{x+518,y,x,height}})
            zone(outside,A::Settings);
        c.dropShadow({x,y+7,518,height},9,14,{0,0,0,210});
        box({x-1,y-1,520,height+2},rgb(0x50596a),9);
        box({x,y,518,height},rgb(0x1b1e25),8);
        box({x+1,y+1,516,46},whiteGlass(13),7);
        label("Settings",x+20,y+12,20,text,true);
        btn({x+329,y+10,134,26},"Metering  >",A::ScopeSettings,1,false,mint,"Analyzer settings and windows",-1,-1,14);
        btn({x+474,y+10,31,26},"x",A::Settings);
        label("Theme",x+20,y+60,18,text,true);
        for(int i=0;i<int(themeNames.size());++i) {
            const auto choice=UiTheme(i);
            const bool selected=s.theme==choice;
            Rect r{x+20+162.f*i,y+89,154,41};
            box(r,selected?gold:r.contains(s.mx,s.my)?low:edge,5);
            box({r.x+1,r.y+1,r.w-2,r.h-2},raised,4);
            c.theme=choice;
            box({r.x+10,r.y+9,26,23},black,3);
            box({r.x+12,r.y+11,22,6},muted,1);
            box({r.x+12,r.y+19,7,11},edge,1);
            box({r.x+21,r.y+19,13,11},desk,1);
            c.theme=s.theme;
            label(themeNames[i],r.x+44,r.y+12,14,selected?gold:text,true,r.w-48);
            zone(r,A::ChooseTheme,i,-1,-1,themeNames[i]);
        }
        box({x+20,y+146,478,1},edge);
        y+=100;
        label("UI Scale",x+20,y+64,18,text,true);
        label("Relative to the system display scale",x+20,y+89,15,low);
        center(num(s.uiScale)+"%",{x+394,y+57,106,46},26,gold);
        btn({x+20,y+120,34,28},"-",A::UiScale,s.uiScale-5);
        btn({x+464,y+120,34,28},"+",A::UiScale,s.uiScale+5);
        const float start=x+72,end=x+446,step=(end-start)/15,knob=start+(s.uiScale-75)*step/5;
        box({start,y+132,end-start,4},edge,2);
        box({start,y+132,knob-start,4},gold,2);
        for(int i=0;i<=15;++i) box({start+i*step,y+141,1,i%5==0?6.f:3.f},i%5==0?low:muted);
        c.fillEllipse(knob,y+134,8,8,gold);
        zone({start,y+117,end-start,34},A::ScaleSlider,-1,-1,-1,"Release to apply   /   Double-click to reset");
        constexpr int choices[]={75,85,90,100,110,125,150};
        for(int i=0;i<7;++i) btn({x+20+i*69.f,y+163,64,29},num(choices[i])+"%",A::UiScale,choices[i],
            s.uiScale==choices[i],gold,"Set interface scale",-1,-1,14);
        const bool fit=s.drag.action!=A::ScaleSlider && s.fittedScale+1<s.uiScale;
        label(fit?"Fitted to "+num(s.fittedScale)+"% for this window. Enlarge it to use the full scale.":
            "Smaller values show more tracks. Larger values enlarge controls.",x+20,y+208,15,fit?gold:low,false,478);
        label("Applies to the workspace and ARC. Saved on exit.",x+20,y+229,14,muted);
        box({x+20,y+257,478,1},edge);
        label("VST2 and VST3 plug-ins",x+20,y+276,18,text,true);
        label("Auto scan on startup",x+20,y+310,15,low);
        btn({x+175,y+304,64,30},s.plugins->autoScan?"On":"Off",A::PluginAuto,-1,s.plugins->autoScan,mint,
            "Toggle scanning for new plug-ins on startup");
        btn({x+286,y+288,212,36},"Manage plug-in folders",A::PluginBrowser,-1,false,mint,
            "Choose folders and rescan plug-ins",3);
        box({x+20,y+346,478,1},edge);
        label("Audio",x+20,y+361,17,text,true);
        label(S(f.audioBackend)+"   /   "+num(e.exportRate())+" Hz   /   "+
              (s.outputAvailable && S(f.audioBackend)!="Off"?(s.inputAvailable?"Input + output":"Output only"):"Offline"),
              x+90,y+363,14,low,false,269);
        btn({x+364,y+355,134,31},"Audio setup",A::AudioSetup,-1,false,mint,
            "Choose input, output, sample rate and buffer size",-1,-1,14);
        label(s.recoveryInfo,x+20,y+396,14,low,false,239);
        btn({x+266,y+390,98,26},"Snapshot",A::WriteDraft,-1,false,gold,
            "Write a local recovery copy now. File opens the previous manual save.",-1,-1,13);
        btn({x+370,y+390,128,26},"Recover session",A::RestoreDraft,-1,!s.interruptedDraft.empty(),mint,
            "Open an interrupted session as an unsaved copy",-1,-1,13);
        y+=65;
        box({x+20,y+355,478,1},edge);
        btn({x+20,y+368,148,29},"Reset scale to 100%",A::UiScale,100,false,gold,"Use system scaling",-1,-1,14);
        btn({x+388,y+368,110,29},"Done",A::Settings,-1,true,mint);
    }
    void midiMappings() {
        constexpr int perPage=8;
        const int count=int(p.midiBindings.size());
        const int pages=std::max(1,(count+perPage-1)/perPage);
        const int page=std::clamp(s.midiBindingPage,0,pages-1);
        const float width=784,height=222+std::clamp(count,3,perPage)*37.f;
        const float x=std::floor((w-width)*.5f),y=std::floor((h-height)*.5f);
        const float right=x+width-20,bottom=y+height;
        s.targets.clear();
        box({0,0,w,h},black.withAlpha(150));
        for(Rect outside:{Rect{0,0,w,y},Rect{0,bottom,w,h-bottom},Rect{0,y,x,height},Rect{x+width,y,w-x-width,height}})
            zone(outside,A::MidiBindings);
        c.dropShadow({x,y+6,width,height},10,16,{0,0,0,205});
        box({x-1,y-1,width+2,height+2},rgb(0x53576a),9);
        box({x,y,width,height},rgb(0x1b1e25),8);
        box({x+1,y+1,width-2,48},whiteGlass(12),7);
        label("MIDI mappings",x+20,y+12,21,text,true);
        label(num(count)+(count==1?" control":" controls"),x+201,y+17,14,lilac,true);
        btn({right-13,y+11,26,26},"x",A::MidiBindings,-1,false,lilac,"Close mappings");
        label("MIDI INPUT",x+21,y+70,14,low,true);
        const Rect input{x+123,y+60,width-143,34};
        box(input,input.contains(s.mx,s.my)?edge:background,4);
        label(s.midiInput.empty()?"No input selected":s.midiInput,input.x+12,input.y+7,16,text,true,input.w-141);
        label("Next input  >",right-108,input.y+8,14,lilac,true);
        zone(input,A::MidiInput,-1,-1,-1,"Cycle available MIDI inputs");
        label("Turn on MIDI Learn, click a highlighted control, then move a knob or fader on the controller.",
              x+20,y+106,15,low);
        if (count) {
            label("CHANNEL",x+24,y+141,13,muted,true);
            label("CC",x+108,y+141,13,muted,true);
            label("TRACK",x+166,y+141,13,muted,true);
            label("DEVICE",x+310,y+141,13,muted,true);
            label("CONTROL",x+471,y+141,13,muted,true);
            for(int i=0;i<perPage && page*perPage+i<count;++i) {
                const int index=page*perPage+i;
                const auto& m=p.midiBindings[index];
                const auto info=midiName(s,m.id);
                const float row=y+163+i*37.f;
                const Rect r{x+16,row,width-32,34};
                box(r,r.contains(s.mx,s.my)?raised:i%2?desk:rgb(0x20242c),4);
                center(num(m.channel+1),{x+24,row,60,34},15,low);
                box({x+98,row+6,39,22},lilac.withAlpha(32),4);
                center(num(m.cc),{x+98,row+6,39,22},15,lilac);
                label(info.track,x+166,row+8,15,text,true,135);
                label(info.device,x+310,row+8,15,low,false,151);
                label(info.control,x+471,row+8,15,mint,true,192);
                btn({right-85,row+4,81,26},"Remove",A::RemoveBinding,index,false,coral,
                    "Unmap "+info.control+" from CC "+num(m.cc),-1,-1,14);
            }
        } else {
            center("No controls mapped yet",{x,y+163,width,31},20,text);
            center("Mappings are saved with this project.",{x,y+200,width,24},15,low,false);
        }
        box({x+18,bottom-53,width-36,1},edge);
        btn({x+20,bottom-41,153,29},s.midiLearn?"Stop MIDI Learn":"Start MIDI Learn",A::MidiLearn,-1,true,
            lilac,"Toggle MIDI Learn   /   Ctrl+M",-1,-1,14);
        label("Ctrl+M",x+185,bottom-35,14,muted,true);
        if (pages>1) {
            if (page>0) btn({x+301,bottom-41,34,29},"<",A::MidiBindingPage,-1,false,lilac,"Previous mappings");
            center(num(page+1)+" / "+num(pages),{x+339,bottom-41,106,29},15,text);
            if (page+1<pages) btn({x+449,bottom-41,34,29},">",A::MidiBindingPage,1,false,lilac,"Next mappings");
        }
        btn({right-98,bottom-41,98,29},"Done",A::MidiBindings);
    }
    int firstInput() const {
        const auto& active=s.audioPanel.active;
        return active.backend=="asio"?std::max(0,active.asioInput)*2+1:1;
    }
    S inputChannels() const {
        const auto& panel=s.audioPanel;
        if(panel.active.backend!="asio") return "1+2";
        const int first=firstInput();
        if(panel.active.asioInput<0 || first>panel.asio.inputs) return "Off";
        if(first==panel.asio.inputs) return num(first);
        return num(first)+"+"+num(first+1);
    }
    #include "Routing24.inc"
    void outputPicker() {
        auto* t=s.track(s.routeRow);
        if(!t) {s.routeRow=-1;s.picking=false;return;}
        if(s.routeSources) {sourcePicker(*t);return;}
        std::vector<int> groups;
        for(int i=0;i<int(p.tracks.size());++i)
            if(p.tracks[i].type==TrackType::Group && i!=s.routeRow) groups.push_back(i);
        constexpr int perPage=7;
        const int pages=std::max(1,(int(groups.size())+perPage-1)/perPage);
        s.routePage=std::clamp(s.routePage,0,pages-1);
        const bool channels=t->type==TrackType::Audio || t->type==TrackType::Midi;
        const bool hardware=t->type==TrackType::Audio && t->pluginSource.empty();
        auto r=devicePickerShell(486,(channels?291.f:191.f)+std::min(perPage,int(groups.size()))*39+(pages>1?38:0),A::BrowseInsert);
        const float x=r.x+17,y=r.y;
        label((channels?"Audio routing   /   ":"Output   /   ")+t->name,x,y+13,19,text,true,398);
        if(channels) {
            const int first=firstInput();
            const S pair=inputChannels();
            const bool numbered=hardware && pair!="Off";
            const S inputs[]={numbered?"Stereo "+pair:S("Stereo"),
                numbered?"Mono "+num(first):S("Mono L"),numbered?"Mono "+num(first+1):S("Mono R"),"L + R"};
            const S hints[]={"Keep left and right separate", "Use only "+(numbered?"input "+num(first):S("the left channel"))+" on both sides",
                "Use only "+(numbered?"input "+num(first+1):S("the right channel"))+" on both sides", "Average left and right to mono"};
            if(numbered && pair==num(first)) {
                label("Mono "+pair+"   /   Single input feeds both sides",x+95,y+65,14,mint,true,352);
            } else for(int k=0;k<4;++k)
                btn({x+95+k*90,y+(hardware?59.f:93.f),86,28},inputs[k],A::AudioSource,s.routeRow,int(t->inputSource)==k,mint,hints[k],k,-1,inputs[k].size()>10?11:13);
            label("Output",x,y+133,15,text,true);
            if(!hardware) {
                const auto* instrument=p.findDevice(t->pluginSource);
                label("Source",x,y+65,15,text,true);
                if(t->type==TrackType::Midi) label("Instrument output 1",x+95,y+65,15,mint,true,348);
                else label("Bus "+num(t->pluginBus+1)+"   /   "+(instrument?instrument->name:"Missing instrument"),x+95,y+65,15,instrument?mint:coral,true,348);
                label("Channels",x,y+99,15,text,true);
                label(hints[int(t->inputSource)],x+95,y+134,13,low);
            }
        }
        if(hardware) {
            label("Input",x,y+65,15,text,true);
            label("Monitor",x,y+99,15,text,true);
            constexpr const char* modes[]={"Auto","In","Off"};
            constexpr const char* tips[]={"Listen while armed","Always listen, even when disarmed","Record without software monitoring"};
            for(int k=0;k<3;++k) {
                const float left=x+95+k*121;
                btn({left,y+93,116,28},modes[k],A::MonitorMode,s.routeRow,int(t->monitoring)==k,gold,tips[k],k,-1,14);
            }
            label(s.inputAvailable?tips[int(t->monitoring)]:"No audio input detected",x+95,y+134,13,s.inputAvailable?low:coral);
        }
        auto option=[&](int index,float top) {
            const auto& dest=*s.track(index);
            const bool active=t->output==dest.id || (t->output.empty() && &dest==&p.master);
            const bool safe=p.canRoute(*t,dest.id);
            Rect row{x,top,452,34};
            box(row,active?mint.withAlpha(37):row.contains(s.mx,s.my) && safe?edge:raised,4);
            label(dest.name,x+12,top+8,15,active?mint:safe?text:muted,true,283);
            if(!safe) label("Unavailable",x+323,top+9,13,muted,true);
            else {
                const auto* parent=p.findTrack(dest.output);
                label(active?"Current":parent?"> "+parent->name:"",x+323,top+9,13,active?mint:low,true,118);
                zone(row,A::RouteOutput,s.routeRow,index,-1,"Route "+t->name+" to "+dest.name);
            }
        };
        const float firstOption=y+(channels?163:63);
        option(int(p.tracks.size()),firstOption);
        for(int k=0;k<perPage && s.routePage*perPage+k<int(groups.size());++k)
            option(groups[s.routePage*perPage+k],firstOption+39+39*k);
        if(pages>1) {
            btn({x,y+r.h-117,36,28},"<",A::RoutePage,-1);
            center(num(s.routePage+1)+" / "+num(pages),{x+36,y+r.h-117,380,28},14,low);
            btn({x+416,y+r.h-117,36,28},">",A::RoutePage,1);
        }
        label("Groups sum their inputs before effects. Feedback is blocked.",x,y+r.h-76,14,low,false,454);
        if(p.canRoute(*t,t->output,true))
            btn({x,y+r.h-49,452,33},"+ Route through a new group",A::NewGroup,s.routeRow);
        else center("Group nesting limit reached",{x,y+r.h-49,452,33},14,muted);
    }
    void picker() {
        if (s.routeRow>=0) {outputPicker();return;}
        if (s.settingsOpen) {settings();return;}
        if (s.chainPicking) {chainPicker();return;}
        if (s.automationPicking) {automationPicker();return;}
        if (!s.presetDevice.empty()) {presetPicker();return;}
        nativePicker();
    }
    void trackOffset(int i,const Track& t,Rect r) {
        if(t.type!=TrackType::Audio && t.type!=TrackType::Midi) return;
        const bool dragging=s.drag.action==A::TrackOffset && s.drag.row==i;
        const double ms=dragging?s.offsetPreviewMs:t.boundedOffsetMs();
        const bool locked=e.recording();
        const bool hover=!locked && r.contains(s.mx,s.my);
        const S value=(ms>0?"+"+num(ms,1):num(ms,1))+" ms";
        const S title=r.w<90?value:"Offset  "+value;
        box(r,dragging?gold.withAlpha(32):hover?edge:raised,3);
        center(title,r,c.textWidth(title,12,false)>r.w-6?11:12,locked?muted:ms!=0?gold:hover?text:low,false);
        zone(r,A::TrackOffset,i,-1,-1,locked?"Stop recording to adjust playback timing":
            "Up later  /  Down earlier  /  Shift 0.1 ms  /  Double-click resets");
    }
    // The master stays pinned. Only project tracks count toward the scroll range.
    void channelScrollbar(Rect rail,int shown,int total) {
        if(total<=shown || shown<1 || rail.w<40) return;
        const bool dragging=s.drag.action==A::ChannelScrollbar;
        const bool hot=dragging || rail.contains(s.mx,s.my);
        const float size=std::max(30.f,rail.w*float(shown)/total);
        const float left=rail.x+(rail.w-size)*s.mixerTop/(total-shown);
        const float mid=rail.y+rail.h*.5f;
        const float hh=hot?6.f:4.5f;
        box({rail.x,mid-4,rail.w,8},black,4);
        const Rect thumb{left,mid-hh,size,2*hh};
        box(thumb,dragging?gold:hot?text:rgb(0x93969b),hh);
        for(int j=-1;j<=1;++j) box({left+size*.5f+j*4-1,mid-2,1.5f,4},desk,1);
        zone(rail,A::ChannelScrollbar,-1,-1,-1,
            "Channels "+num(s.mixerTop+1)+"-"+num(s.mixerTop+shown)+" of "+num(total)+
            "   /   Drag or click to jump   /   Wheel over strips");
        s.targets.back().plot=thumb;
    }
    void dockMixer() {
        const int n=int(p.tracks.size());
        const float width=w-side;
        const int shown=std::min(n,std::max(1,int((width-8)/106)-1));
        s.channelsVisible=shown;
        s.mixerTop=std::clamp(s.mixerTop,0,n-shown);
        const float cw=std::min(165.f,(width-8)/(shown+1));
        box({side,deck,width,foot-deck},background);
        box({side,deck,width,1},edge);
        label("MIXER",side+12,deck+7,14,muted,true);
        if(n>shown) channelScrollbar({side+84,deck+5,width-306,22},shown,n);
        else label("Select a channel to inspect its chain",side+90,deck+6,14,low);
        btn({w-206,deck+4,118,23},"Show chain",A::RackFocus,s.row,false,gold,"Show selected devices",0,-1,14);
        if(n>shown) {
            btn({w-80,deck+4,31,23},"<",A::MixScroll,-1);
            btn({w-43,deck+4,31,23},">",A::MixScroll,1);
        }
        const float y=deck+31,top=y+59,bottom=foot-36;
        for(int a=0;a<=shown;++a) {
            const int i=a==shown?n:s.mixerTop+a;
            auto& t=*s.track(i);
            float x=a==shown?w-cw-4:side+5+a*cw;
            auto col=i==n?gold:color(i);
            box({x,y,cw-3,foot-y-4},s.row==i?rgb(0x30343c):desk,4);
            box({x,y,cw-3,3},col);
            zone({x,y,cw-3,foot-y-4},A::Track,i,-1,-1,"Select "+t.name);
            label(t.name,x+7,y+7,14,col,true,cw-38);
            btn({x+cw-29,y+6,21,20},"+",A::BrowseInsert,i,false,gold,"Insert on "+t.name);
            if(t.type==TrackType::Audio || t.type==TrackType::Midi)
                trackOffset(i,t,{x+5,y+30,cw-13,19});
            else sourceButton(i,t,{x+5,y+30,cw-13,19});
            const float fx=x+cw*.48f;
            float fy=bottom-(bottom-top)*std::clamp((e.stripValue(t,false)+60)/66,0.f,1.f);
            box({fx-3,top,6,bottom-top},black,3);
            box({fx-2,fy,4,bottom-fy},col.withAlpha(130));
            for(int mark:{0,-12,-24,-48}) {
                float yb=bottom-(bottom-top)*(mark+60)/66;
                box({fx-12,yb,24,1},mark?edge:gold);
            }
            box({fx-13,fy-7,26,14},low,3);
            box({fx-13,fy-1,26,2},black);
            zone({fx-16,top,32,bottom-top},A::Fader,i,-1,-1,"Volume   /   Double-click for unity");
            meter({x+cw*.72f,top,12,bottom-top},t);
            if(t.type!=TrackType::Return) {
                dial(x+cw*.18f,top+13,11,.5f+e.stripValue(t,true)*.5f,col);
                zone({x+3,top-2,cw*.30f,33},A::Pan,i,-1,-1,"Pan   /   Double-click to center");
            }
            stripButtons(i,x+5,foot-26,18);
            center(num(e.stripValue(t,false),1),{x+65,foot-26,cw-69,20},13,col);
        }
    }
    void mixer() {
        const bool hasInactive=e.inactiveCount()!=0;
        const int n=int(p.tracks.size());
        s.channelsVisible=std::max(1,int((w-side-14)/118)-1);
        s.mixerTop=std::clamp(s.mixerTop,0,std::max(0,n-s.channelsVisible));
        const int shown=std::min(n,s.channelsVisible);
        float cw=std::min(175.f,(w-side-12)/(shown+1));
        const float barH=n>shown?18.f:0.f;
        s.mixMax=std::max(158.f,foot-head-338-barH);
        const float rackH=s.mixRack?std::clamp(s.mixHeight>0?s.mixHeight:h*.235f,158.f,s.mixMax):0;
        const float dividerY=foot-(s.mixRack?rackH+8:0);
        const float floorY=dividerY-barH;
        const float room=floorY-head;
        const bool tight=room<466;
        // When the rack is open, its own device row can replace duplicate insert
        // slots on short displays. Preserve 60 px of fader travel with both sends.
        const bool mini=room<279;
        const float insertStep=room<360?23.f:26.f;
        const float insertHeight=insertStep-3;
        int returns=0;
        for(const auto& t:p.tracks) if(t.type==TrackType::Return) ++returns;
        s.sendPage=std::clamp(s.sendPage,0,std::max(0,(returns-1)/2));
        const int sendRows=std::min(2,returns-2*s.sendPage);
        // Share a row with the peak readout to preserve at least 60 px of fader travel.
        const bool sharePeak=room<352 && sendRows==2;
        label("MIXER",side+14,head+10,16,gold,true);
        label(n?num(s.mixerTop+1)+" - "+num(s.mixerTop+shown)+" / "+num(n):"Master",side+78,head+11,14,low,true,w-side-(returns>2?644:490));
        if(w-side>(returns>2?1190:1050)) label("Drag inserts    /    Ctrl copies    /    Shift for fine gain",side+222,head+11,14,low);
        if(returns>2) {
            btn({w-558,head+5,28,26},"<",A::SendPage,-1,false,gold,"Previous sends");
            center("Sends "+num(2*s.sendPage+1)+"-"+num(std::min(returns,2*s.sendPage+2)),{w-530,head+5,96,26},13,low);
            btn({w-434,head+5,28,26},">",A::SendPage,1,false,gold,"Next sends");
        }
        btn({w-398,head+5,89,26},"+ Group",A::NewGroup,-1,false,mint,"Create a group, then choose it from a channel output",-1,-1,14);
        btn({w-303,head+5,97,26},"+ Return",A::NewReturn,-1,false,mint,"Create a shared return channel",-1,-1,14);
        btn({w-200,head+5,105,26},s.mixRack?"Hide rack":"Show rack",A::MixRack,-1,s.mixRack,gold,"Inspect the selected channel below the mixer   /   Ctrl+Alt+4",-1,-1,14);
        if (n>shown) {
            btn({w-88,head+5,34,26},"<",A::TrackScroll,-1);
            btn({w-47,head+5,34,26},">",A::TrackScroll,1);
        }
        float y=head+39;
        for(int a=0;a<=shown;++a) {
            int i=a==shown?n:s.mixerTop+a;
            auto& t=*s.track(i);
            float x=a==shown?w-6-cw:side+6+cw*a;
            auto col=i==n?gold:color(i);
            bool selected=i==s.row;
            const Rect channel{x,y,cw-4,floorY-y-6};
            box(channel,desk,5);
            if(selected) {
                c.strokeRect({x+.5f,y+.5f,cw-5,channel.h-1},col.withAlpha(185),1.f);
                box({x+2,y+4,cw-8,30},col.withAlpha(30),3);
            }
            c.glass({x+1,y+2,cw-6,32},4,selected?.55f:.29f);
            box({x,y,cw-4,selected?4.f:2.5f},col);
            box({x+5,y+34,cw-14,1},black.withAlpha(108));
            const S channelName=s.renaming && selected?s.renameText+"|":t.name;
            const float font=c.textWidth(channelName,15,true)>cw-39?12.5f:15.f;
            center(channelName,{x+3,y+4,cw-34,30},font,s.renaming && selected?gold:col);
            zone({x,y,cw-4,floorY-y},A::Track,i,-1,-1,"Select "+t.name);
            btn({x+cw-31,y+8,22,22},"+",A::BrowseInsert,i,false,gold,"Add device to "+t.name);
            const int inserts=room<302?0:room<330?1:std::clamp(int((room-300)/76),2,6);
            const auto levels=e.stripMeter(t.id);
            for (int j=0;j<inserts;++j) {
                float iy=y+37+j*insertStep;
                if(j==inserts-1 && int(t.devices.size())>inserts) {
                    btn({x+7,iy,cw-18,insertHeight},num(t.devices.size()-j)+" more  >",A::RackFocus,i,false,col,"Show remaining devices",j,-1,14);
                } else if(j>=int(t.devices.size())) {
                    box({x+7,iy,cw-18,insertHeight},background,3);
                    if(j==int(t.devices.size())) {
                        center("+ Insert",{x+7,iy,cw-18,insertHeight},14,low);
                        zone({x+7,iy,cw-18,insertHeight},A::BrowseInsert,i,-1,-1,"Add device to "+t.name);
                    }
                } else {
                    auto& d=t.devices[j];
                    box({x+7,iy,cw-18,insertHeight},s.mixRack && selected && s.inspectedDevice==d.id?gold.withAlpha(32):background,3);
                    const auto reason=hasInactive?e.inactiveReason(d.id):S{};
                    c.fillEllipse(x+16,iy+11,3,3,!reason.empty()?gold:d.bypass?muted:mint);
                    label(d.name,x+26,iy+3,14,!reason.empty()?gold:d.bypass?muted:text,false,cw-41);
                    zone({x+7,iy,17,insertHeight},A::Bypass,i,j,-1,reason.empty()?"Bypass "+d.name:reason);
                    zone({x+25,iy,cw-36,insertHeight},A::EditDevice,i,j,1,"Edit "+d.name+"   /   Drag to move   /   Ctrl + drag to copy");
                }
            }
            float py=y+(room<330?43:tight?47:90)+inserts*insertStep;
            auto inputMeter=[&](Rect area) {
                if(!s.inputAvailable || (!t.arm && t.monitoring!=Monitoring::In)) return;
                box(area,black,1);
                area.w*=level(levels.inputPeak);
                box(area,levels.inputPeak>=1?coral:levels.inputPeak>.7f?gold:mint,1);
            };
            const bool hardware=t.type==TrackType::Audio && t.pluginSource.empty();
            const bool channels=t.type==TrackType::Audio || t.type==TrackType::Midi;
            const S inputHint=hardware && (t.arm || t.monitoring==Monitoring::In) && s.inputAvailable?
                "Input "+(levels.inputPeak>1e-5f?num(20*std::log10(levels.inputPeak),1):S("-inf"))+" dBFS   /   ":"";
            const bool routable=t.type==TrackType::Group || t.type==TrackType::Audio || t.type==TrackType::Midi;
            if(routable) {
                const auto* out=t.output.empty()?&p.master:p.findTrack(t.output);
                const bool grouped=out && out->type==TrackType::Group;
                const S destination=grouped?out->name:p.master.name;
                Rect output=tight?Rect{x+48,py-9,cw-59,22}:Rect{x+7,py-52,cw-18,21};
                box(output,output.contains(s.mx,s.my)?edge:grouped?mint.withAlpha(27):raised,3);
                const S title=tight && out==&p.master && destination=="Master" && output.w<76?"Main":destination;
                center((tight?(channels?"I/O ":"> "):"Out   ")+title,output,tight?12:13,grouped?mint:low);
                if(tight && hardware) inputMeter({output.x+3,output.y+18,output.w-6,3});
                zone(output,A::BrowseOutput,i,-1,-1,inputHint+(hardware?"Input, monitor and output":channels?"Stereo or mono channels and output":"Route output")+"   /   Ctrl + click to select "+destination);
            } else if(!tight) center(i==n?"MAIN OUT":"OUT   Master",{x+7,py-52,cw-18,21},12,muted);
            const float offsetY=py+(tight?16:45);
            const float sendY=offsetY+(sharePeak && !mini?0:22);
            const auto panValue=e.stripValue(t,true);
            if(tight) {
                const Rect compactPan{x+7,py-9,routable?38.f:cw-18,22};
                box(compactPan,raised,3);
                center(t.type==TrackType::Return?"RETURN":std::abs(panValue)<.005?"C":
                    num(std::abs(panValue)*100)+(panValue<0?"L":"R"),compactPan,12,levels.panOwner?lilac:low);
                if(t.type!=TrackType::Return) zone(compactPan,A::Pan,i,-1,-1,"Drag to pan   /   Double-click to center");
            } else if (t.type!=TrackType::Return) {
                const float panX=channels?x+32:x+cw*.5f-2;
                dial(panX,py,19,.5f+panValue*.5f,col);
                center(std::abs(panValue)<.005?"C":num(std::abs(panValue)*100)+(panValue<0?" L":" R"),{panX-29,py+20,58,20},14,low);
                zone({panX-29,py-23,channels?54.f:58.f,64},A::Pan,i,-1,-1,"Pan   /   Double-click to center");
                if(channels) {
                    const S pair=inputChannels();
                    const S source=!hardware?(t.type==TrackType::Midi?S("Inst"):"Bus "+num(t.pluginBus+1)):
                        pair=="Off"?S("Off"):pair==num(firstInput())?"In "+pair:
                        t.inputSource==InputSource::Sum?S("L + R"):"In "+(t.inputSource==InputSource::Left?num(firstInput()):
                        t.inputSource==InputSource::Right?num(firstInput()+1):pair);
                    const char* pairModes[]={"Stereo","Mono L","Mono R","L + R"};
                    const S mode=!hardware?pairModes[int(t.inputSource)]:t.monitoring==Monitoring::Auto?"Auto":t.monitoring==Monitoring::In?"In":"Off";
                    const Rect io{x+58,py-21,cw-69,46};
                    box(io,io.contains(s.mx,s.my)?edge:raised,3);
                    center(source,{io.x,io.y,io.w,22},12,!hardware || s.inputAvailable?low:muted);
                    center(mode,{io.x,io.y+21,io.w,22},12,!hardware?(t.inputSource==InputSource::Stereo?low:mint):t.monitoring==Monitoring::In?gold:
                        t.monitoring==Monitoring::Auto && t.arm?mint:low);
                    if(hardware) inputMeter({io.x+3,io.y+21,io.w-6,3});
                    zone(io,A::BrowseOutput,i,-1,-1,inputHint+(hardware?"Input   /   Monitor   /   Output":"Choose stereo, mono left, mono right or mono mix"));
                }
            } else center("RETURN",{x,py-10,cw-4,23},14,muted);
            if(levels.panOwner) box({x+8,py-4,3,10},lilac,1);
            const Rect info{mini?x+51:x+7,offsetY,mini?cw-62:cw-18,19};
            if(t.type==TrackType::Group || t.type==TrackType::Return || i==n) {
                if(!sharePeak || mini) sourceButton(i,t,info);
                else if(t.type!=TrackType::Group) sourceButton(i,t,{x+7,sendY,cw-18,19});
            } else if(!sharePeak || mini) trackOffset(i,t,info);
            int lane=0,skip=2*s.sendPage;
            for(int b=0;b<n && lane<2 && i!=n && t.type!=TrackType::Return;++b) {
                auto& bus=p.tracks[b];
                if(bus.type!=TrackType::Return) continue;
                if(skip>0){--skip;continue;}
                Rect sr{info.x,sendY+lane++*22,info.w,19};
                auto it=std::find_if(t.sends.begin(),t.sends.end(),[&](auto& send){return send.target==bus.id;});
                box(sr,black,2);
                if (it==t.sends.end()) {
                    center("+ "+bus.name,sr,13,muted);
                    zone(sr,A::AddSend,i,b,-1,"Add post-fader send to "+bus.name+" at -18 dB");
                } else {
                    int k=int(it-t.sends.begin());
                    sr.w-=32;
                    box({sr.x,sr.y,sr.w*std::clamp((it->levelDb+60)/66,0.f,1.f),sr.h},color(b).withAlpha(80),2);
                    center(bus.name.substr(0,bus.name.find(' '))+"  "+num(it->levelDb,1),sr,13,text);
                    zone(sr,A::Send,i,k,-1,bus.name+"   /   Drag level   /   Shift for fine gain   /   Right-click to remove send");
                    btn({sr.x+sr.w+1,sr.y,31,19},it->pre?"Pre":"Post",A::TapSend,i,it->pre,gold,"Toggle pre/post fader",k,-1,12);
                }
            }
            const float top=mini?offsetY:sendY+22*sendRows+(tight?18:32),bottom=floorY-(tight?59:82);
            const bool split=!mini && sharePeak && routable;
            if(split) {
                if(t.type==TrackType::Group) sourceButton(i,t,{x+7,top-18,cw-60,16});
                else trackOffset(i,t,{x+7,top-18,cw-60,16});
            }
            const Rect peakBox=split?Rect{x+cw-50,top-18,39,16}:Rect{x+7,top-18,cw-18,16};
            const bool over=levels.peak>=1;
            const auto owner=levels.gainOwner;
            const S peak=levels.peak>.00001f?num(20*std::log10(levels.peak),1):"-inf";
            if(!mini) {
                if(over) box(peakBox,coral.withAlpha(50),3);
                center(split?peak:"Peak  "+peak,peakBox,12,over?coral:low);
                zone(peakBox,A::ResetStrip,i,-1,-1,"Peak "+peak+" dBFS   /   Click to reset");
            }
            if(owner) box({x+5,top,2,bottom-top},lilac);
            float fx=x+(mini?20.f:cw*.44f),fy=bottom-(bottom-top)*std::clamp((e.stripValue(t,false)+60)/66,0.f,1.f);
            for (int mark : {6,0,-6,-12,-18,-24,-36,-48,-60}) {
                float my=bottom-(bottom-top)*(mark+60)/66;
                box({fx-13,my,28,1},mark==0?gold:edge);
                if (!mini && (bottom-top>180 || mark==0 || mark==-24 || mark==-60)) label(num(mark),x+7,my-7,12,muted);
            }
            box({fx-3,top,6,bottom-top},black,3);
            box({fx-2,fy,4,bottom-fy},col.withAlpha(145));
            box({fx-16,fy-8,32,21},black.withAlpha(120),4);
            box({fx-16,fy-10,32,20},rgb(0x666b77),4);
            box({fx-15,fy-9,30,8},rgb(0x9296a0),3);
            c.glass({fx-16,fy-10,32,20},4,.8f);
            box({fx-14,fy-1,28,2},black);
            if(selected)box({fx-10,fy-1,20,1.5f},col);
            const float grab=mini?16.f:23.f;
            zone({fx-grab,top,2*grab,bottom-top},A::Fader,i,-1,-1,owner?"Automated gain   /   Drag to audition   /   Auto Rec to write":"Volume   /   Shift-drag for fine gain   /   Double-click for unity");
            const Rect meterBox{mini?x+38:x+cw*.72f,top,mini?10.f:16.f,bottom-top};
            meter(meterBox,t);
            zone(meterBox,A::ResetStrip,i,-1,-1,"Stereo peak "+peak+" dBFS   /   Reset peak");
            const S prefix=owner==2?"Clip  ":owner==1?"Track  ":"";
            center(prefix+num(e.stripValue(t,false),1)+" dB",{x,floorY-(tight?54:65),cw-4,21},tight||owner?14:16,owner?lilac:col);
            stripButtons(i,x+9,floorY-(tight?29:36),(cw-28)/3);
        }
        if(n>shown) channelScrollbar({side+8,floorY,w-side-cw-16,barH},shown,n);
        if(s.mixRack) {
            s.dock={side,foot-rackH,w-side,rackH};
            rack(side,s.dock.y,rackH>=448);
            divider({side,dividerY,w-side,8},A::MixResize,false,"Resize mixer rack");
        }
    }
    void piano(float top,bool docked) {
        auto* t=s.track(s.row);
        auto* cl=s.selected();
        const bool midi=t && s.noteLane(*t);
        const bool active=midi && cl && cl->mediaId.empty() && cl->lengthQ>0;
        int machine=-1;
        if(active) for(int i=0;i<int(t->devices.size());++i) if(t->devices[i].type=="beatbox") {
            if(auto* drum=e.device(t->devices[i].id)) {
                machine=i;
                for(int pad=0;pad<8;++pad) s.padNotes[pad]=int(std::round(drum->get("note"+num(pad))));
                break;
            }
        }
        s.drumRows=machine>=0 && s.foldDrums &&
            std::all_of(cl->notes.begin(),cl->notes.end(),[&](const Note& n){return s.drumRow(n.pitch)>=0;});
        if(s.drumRows) for(int key:s.padNotes) if(std::count(s.padNotes.begin(),s.padNotes.end(),key)>1) s.drumRows=false;
        const float x0=side, available=w-x0, room=foot-top;
        const bool slim=available<825;
        const float barH=docked?34.f:42.f, rulerH=docked?20.f:24.f;
        const float y=top+barH+rulerH, left=x0+(s.drumRows?107.f:docked?62.f:76.f), width=w-left-8;
        s.maxVelocity=std::clamp(room-barH-rulerH-108,34.f,280.f);
        const float automatic=docked?std::clamp(room*.17f,34.f,62.f):std::clamp(room*.15f,70.f,106.f);
        s.velocityVisible=std::clamp(s.velocityHeight>0?s.velocityHeight:automatic,34.f,s.maxVelocity);
        const float bottom=foot-s.velocityVisible;
        const float height=bottom-y;
        s.keys={};
        box({x0,top,available,room},background);
        box({x0,top,available,barH},desk);
        box({x0,top,available,1},edge);
        label("PIANO ROLL",x0+11,top+(barH-15)/2-1,14,s.noteFocus?gold:low,true);
        if(s.noteFocus) box({x0+10,top+barH-2,89,2},gold);
        float cursor=w-8;
        auto tool=[&](float length,const S& title,A action,int arg,const S& help) {
            cursor-=length;
            btn({cursor,top+5,length,barH-10},title,action,arg,false,gold,help,-1,-1,slim?13.f:14.f);
            cursor-=4;
        };
        if(docked) {
            tool(29,"-",A::Panel,3,"Collapse piano roll");
            tool(slim?56:82,slim?"Expand":"Full screen",A::ViewTab,int(View::Piano),"Expand piano roll");
        } else {
            tool(105,"Arrangement",A::ViewTab,int(View::Arrangement),"Return to the arrangement");
            tool(55,"Dock",A::DockPiano,-1,"Dock the piano roll below the arrangement");
        }
        if(!active || height<48 || width<100) {
            const float cy=y+(foot-y)*.5f;
            box({x0+8,y,available-16,foot-y-5},rgb(0x14171c),5);
            center("Select a MIDI clip or create one",{x0,cy-39,available,30},docked?16:20,low);
            btn({x0+available/2-82,cy+3,164,29},midi?"+ MIDI clip":"+ MIDI track",midi?A::NewClip:A::MidiTrack,docked?3:-1);
            return;
        }
        tool(slim?54:66,"Delete",A::Delete,-1,"Remove the selected note");
        tool(slim?68:80,"Loop clip",A::LoopClip,-1,"Loop this clip in the arrangement");
        if(machine>=0 && s.drumRows) tool(90,"All keys",A::DrumFold,0,"Show chromatic keyboard");
        else if(machine>=0 && !s.foldDrums) tool(90,"Drum rows",A::DrumFold,0,"Show pads when every note is mapped");
        else {
            tool(44,"-12",A::PitchScroll,-12,"Scroll down one octave");
            tool(44,"+12",A::PitchScroll,12,"Scroll up one octave");
        }
        tool(slim?83:104,"Note  1/"+num(4/s.noteLength),A::NoteLength,-1,"Cycle the length of new notes");
        constexpr const char* divisions[]={"1/16","1/32","1/16T","1/8T","1/8","1/4"};
        tool(slim?68:88,S("Grid ")+(s.pianoSnap?divisions[s.pianoGrid]:"Off"),A::PianoGrid,-1,"Cycle the piano grid   /   G");
        tool(slim?31:73,slim?"Q":"Quantize",A::Quantize,-1,"Ctrl+U   /   Snap selected note starts, or all visible notes if none are selected");
        if(cursor>x0+225)tool(65,s.midiDraw?"Draw on":"Draw B",A::ToggleDraw,-1,"B toggles drawing   /   Double-click a cell to add a note");
        if(cursor>x0+278) {
            tool(30,"+",A::PianoZoom,1,"Zoom in   /   Ctrl + wheel over the notes");
            tool(30,"-",A::PianoZoom,-1,"Zoom out   /   Shift + wheel pans");
        }
        const auto& selection=s.noteMarquee.active?s.noteMarquee.notes:s.noteSelection;
        if(cursor>x0+150) {
            const float room=cursor-x0-122;
            const auto whole=selection.size()>1?num(selection.size())+" notes selected":
                t->name==cl->name?t->name:t->name+"  /  "+cl->name;
            const auto shortTitle=selection.size()>1?num(selection.size())+" notes":cl->name;
            const auto title=c.textWidth(whole,15,true)<=room?whole:shortTitle;
            label(title,x0+113,top+(barH-15)/2-1,room<90?13:15,color(s.row),true,room);
        }

        s.keys={left,y,width,height};
        s.updatePianoViewport(*cl);
        const double from=s.pianoLeft,to=from+s.pianoSpan;
        s.pianoRows=s.drumRows?8:docked?std::clamp(int(height/12),10,24):std::clamp(int(height/20),12,50);
        if(s.centerPitch>=0) s.high=s.centerPitch+s.pianoRows/2;
        s.high=std::clamp(s.high,s.pianoRows-1,127);
        float rh=height/s.pianoRows;
        const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        auto pitchName=[&](int key){
            if(s.drumRows && s.drumRow(key)>=0) return S(drumNames[7-s.drumRow(key)]);
            return S(names[key%12])+num(key/12-1);
        };
        int arc=-1;
        for(int i=0;i<int(t->devices.size());++i)
            if(t->devices[i].type=="arc") { arc=i; break; }
        const Rect ruler{left,y-rulerH,width,rulerH};
        const bool hover=ruler.contains(s.mx,s.my);
        box(ruler,hover?edge:raised);
        btn({x0+7,y-rulerH,left-x0-9,rulerH-1},"Fit",A::PianoZoom,0,false,gold,"Fit the whole clip",-1,-1,12);
        zone(ruler,A::PianoSeek,s.row,-1,-1,"Click to seek   /   Double-click to fit   /   Shift + wheel to pan");
        zone(s.keys,A::AddNote,s.row,-1,-1,"Double-click to draw   /   B for Draw   /   Drag to select   /   Ctrl + wheel zooms");
        for(int j=0;j<s.pianoRows;++j) {
            const int key=s.drumRows?s.padNotes[7-j]:s.high-j;
            float yy=y+rh*j;
            bool sharp=names[key%12][1]=='#';
            const bool down=s.arcKey==key && s.drag.action==A::Key && s.drag.row==s.row;
            Rect keyBox{x0+7,yy,left-x0-9,rh};
            bool over=keyBox.contains(s.mx,s.my);
            Color lane=sharp?rgb(0x181b21):key%12==0?rgb(0x2c343e):rgb(0x22252d);
            box({left,yy,width,rh-1},down||over?rgb(0x363c46):lane);
            box({keyBox.x,yy,keyBox.w,rh-1},down?gold:sharp?black:over?text:rgb(0xc9cdd4),1);
            if(s.drumRows) {
                box(keyBox,down?gold:over?edge:raised,2);
                if(rh>=11) center(pitchName(key)+"  "+num(key),keyBox,std::min(13.f,rh),down?black:text);
                zone(keyBox,A::Key,s.row,machine,key,"Play "+pitchName(key));
                continue;
            }
            if(sharp && !down) {
                const Rect blackKey{keyBox.x,yy,keyBox.w*.60f,rh-1};
                box(blackKey,over?edge:rgb(0x383c43),2);
                c.glass(blackKey,2,.57f);
                box({blackKey.x+blackKey.w-3,yy+2,1,std::max(1.f,rh-5)},whiteGlass(50));
            } else if(rh>=10)c.glass({keyBox.x,yy,keyBox.w,rh-1},1,.46f);
            if(!sharp && (rh>=16 || key%12==0 || key%12==5))
                center(pitchName(key),keyBox,std::min(14.f,rh),black);
            if(machine>=0 || arc>=0) zone(keyBox,A::Key,s.row,machine>=0?machine:arc,key,"Audition "+pitchName(key));
        }

        box({x0+6,bottom,w-x0-14,foot-bottom-3},desk);
        box({x0+6,bottom,w-x0-14,1},edge);
        const bool hasNote=s.note>=0 && s.note<int(cl->notes.size());
        center("Velocity",{x0+4,bottom+3,left-x0-6,17},docked?12:14,low);
        if(hasNote && foot-bottom>=34)
            center(num(cl->notes[s.note].velocity*127),{x0+4,bottom+18,left-x0-6,15},13,gold);
        const double px=width/s.pianoSpan;
        const double bar=4.*std::max(1,p.numerator)/std::max(1,p.denominator);
        double tick=s.pianoStep();
        while(tick*px<8) tick*=2;
        for(double q=std::ceil(from/tick-1e-9)*tick;q<to;q+=tick) {
            const float xx=left+float((q-from)*px);
            const bool beat=std::abs(std::remainder(q,1))<1e-6;
            box({xx,y,1,foot-y-4},beat?edge:edge.withAlpha(110));
        }
        // Keep the bar and beat legible even when a single beat nearly
        // fills the viewport and neither adjacent bar line is visible.
        const double beatQ=bar/std::max(1,p.numerator);
        if(s.pianoSpan<cl->lengthQ && beatQ*px>=60) {
            for(double b=std::ceil(from/beatQ-1e-9);b*beatQ<to;++b) {
                const double barIndex=std::floor(b/std::max(1,p.numerator));
                const double beatIndex=b-barIndex*std::max(1,p.numerator);
                if(beatIndex==0) continue;
                const float xx=left+float((b*beatQ-from)*px);
                if(w-xx>54) label(num(barIndex+1)+"."+num(beatIndex+1),xx+5,y-rulerH+2,12,muted);
            }
        }
        int stride=1;
        while(bar*stride*px<36 && stride<(1<<26)) stride*=2;
        for(double b=std::ceil(from/(stride*bar)-1e-9)*stride;b*bar<to;b+=stride) {
            const float xx=left+float((b*bar-from)*px);
            box({xx,y-rulerH+4,1,foot-y+rulerH-8},rgb(0x4f5562));
            if(w-xx>45) label(num(b+1),xx+5,y-rulerH+2,13,low,true);
        }
        const float velY=bottom+6, velH=foot-velY-8;
        const float right=left+width;
        if(s.pianoSpan<cl->lengthQ) {
            const float length=std::max(4.f,float(width*s.pianoSpan/cl->lengthQ));
            box({std::min(right-length,left+float(width*from/cl->lengthQ)),y-2,length,2},gold);
        }
        // Register the selected note last so a chord's coincident velocity stems
        // can still be edited by selecting each note on the grid.
        for(int k=0;k<=int(cl->notes.size());++k) {
            const bool chosen=k==int(cl->notes.size());
            if((chosen && !hasNote) || (!chosen && k==s.note)) continue;
            const int i=chosen?s.note:k;
            const auto& n=cl->notes[i];
            const auto len=cl->visibleLength(n);
            if(n.startQ<0 || n.startQ>=to || n.startQ+len<=from || len<=0 || n.pitch<0 || n.pitch>127) continue;
            const Color col=selection.contains(i)?gold:color(s.row);
            const Rect r=s.pianoRect(n,len);
            if(r.w>0) {
                box(r,r.contains(s.mx,s.my)?text:col,2);
                if(selection.contains(i) && r.w>=10 && r.h>=6)
                    box({r.x+1,r.y+1,r.w-2,1},whiteGlass(174));
                if(r.w>33 && rh>=15) label(pitchName(n.pitch),r.x+4,r.y+(r.h-13)*.5f-1,13,black,true,r.w-6);
                zone(r,A::MoveNote,s.row,i,-1,"Move "+pitchName(n.pitch)+"   /   Ctrl+drag to copy   /   Alt-drag velocity   /   Double-click to remove");
                if(n.startQ+len<=to+1e-9) {
                    const float grip=std::min(7.f,r.w*.38f);
                    if(r.w>15) box({r.x+r.w-4,r.y+2,1,r.h-4},black.withAlpha(120));
                    zone({r.x+r.w-grip,r.y,grip,r.h},A::ResizeNote,s.row,i,-1,"Drag to resize selected notes");
                }
            }
            if(n.startQ<from) continue;
            float vx=std::clamp(left+float((n.startQ-from)*px)+3,left+4,right-5);
            float amp=std::clamp(n.velocity,0.f,1.f)*velH;
            box({vx-1.5f,velY+velH-amp,3,amp},col);
            c.fillEllipse(vx,velY+velH-amp,3.6f,3.6f,black);
            c.fillEllipse(vx,velY+velH-amp,2.8f,2.8f,col);
            zone({vx-4,velY,9,velH},A::Velocity,s.row,i,-1,"Drag selected velocities   /   "+pitchName(n.pitch));
        }
        if(s.noteMarquee.active) {
            const auto r=s.noteMarquee.box;
            box(r,gold.withAlpha(25));
            box({r.x,r.y,r.w,1},gold);
            box({r.x,r.y+r.h,r.w,1},gold);
            box({r.x,r.y,1,r.h},gold);
            box({r.x+r.w,r.y,1,r.h},gold);
        }
        const double q=e.playhead()-cl->startQ;
        if(q>=from && q<to) {
            float xx=left+float((q-from)*px);
            glowLine(xx,y-rulerH,foot-y+rulerH-4);
            box({xx-2,y-rulerH,6,5},gold,1);
        }
        divider({x0+6,bottom-3,w-x0-14,6},A::VelocityResize,false,"Resize velocity lane");
    }
    void clips(bool pads) {
        const bool compact=pads && w-side<930;
        label(pads?(compact?"LIVE":"PERFORMANCE"):"SESSION",side+16,head+12,16,gold,true);
        btn({w-194,head+6,181,30},"Back to arrangement",A::Back);
        const float gridX=side+(pads?(compact?220:381):245);
        const float gridW=compact?98:114;
        const char* names[]={"Now","Beat","Bar","1/8","1/16"};
        btn({gridX,head+6,gridW,30},"Launch  "+S(names[int(s.launchGrid)]),A::LaunchGrid,-1,
            s.launchGrid!=Engine::LaunchGrid::Now,mint,"Launch timing   /   Ctrl+6 to 9   /   Ctrl+0 for immediate",-1,-1,14);
        if(!s.queuedSlots.empty())
            btn({gridX+gridW+4,head+6,compact?64.f:75.f,30},"Cancel",A::CancelLaunch,-1,true,gold,
                "Cancel pending launches and keep current clips playing",-1,-1,14);
        const int total=int(p.scenes.size());
        s.scenePage=std::clamp(s.scenePage,0,std::max(0,(total-1)/8));
        const int start=s.scenePage*8,stop=std::min(start+8,total);
        auto populated=[&](int j) {
            return std::any_of(p.tracks.begin(),p.tracks.end(),[&](const auto& t){
                return j<int(t.slots.size()) && t.slots[j].has_value();
            });
        };
        auto pages=[&](float x,float y) {
            btn({x,y,30,28},"<",A::ScenePage,-1,false,gold,"Previous scenes");
            center(num(start+1)+"-"+num(stop),{x+30,y,61,28},13,text);
            btn({x+91,y,30,28},">",A::ScenePage,1,false,gold,"Next scenes");
        };
        if (pads) {
            btn({side+(compact?67:157),head+6,compact?78.f:116.f,30},compact?"Session":"Edit session",A::ViewTab,int(View::Session));
            if(total>8) pages(w-330,head+7);
            btn({side+(compact?151:281),head+6,compact?64.f:92.f,30},"Mixer",A::MixRack,-1,s.performanceMixer,gold,"Toggle the live mixer");
            deck=s.performanceMixer?foot-std::clamp(h*.30f,178.f,340.f):foot;
            const float pw=(w-side-24)/4,ph=(deck-head-60)/2;
            for(int i=start;i<stop;++i) {
                Rect r{side+16+(i%4)*pw,head+54+(i-start)/4*ph,pw-9,ph-10};
                if(!populated(i)) {
                    box(r,desk,10);
                    center(p.scenes[i],r,19,muted);
                    center("Empty",{r.x,r.y+r.h-48,r.w,24},14,muted);
                    continue;
                }
                const auto col=color(i);
                bool on=s.scene==i;
                const bool queued=s.queuedScene==i;
                box(r,col.withAlpha(on?255:r.contains(s.mx,s.my)?110:48),10);
                label((i<9?"0":"")+num(i+1),r.x+16,r.y+13,16,on?black:col,true);
                center(p.scenes[i],r,23,on?black:col);
                c.glass(r,4,on?.68f:.35f);
                if(queued) {
                    c.strokeRect(r,gold,2);
                    Rect badge{r.x+r.w/2-43,r.y+r.h-37,86,23};
                    box(badge,gold,4);center("QUEUED",badge,13,black,true);
                } else play({r.x+r.w/2-12,r.y+r.h-48,24,24},on?black:col);
                zone(r,A::Scene,i,-1,-1,(queued?"Cancel ":"Launch ")+p.scenes[i]);
            }
            if(s.performanceMixer) {
                s.dock={side,deck,w-side,foot-deck};
                dockMixer();
            }
            return;
        }
        std::vector<int> lanes;
        for (int j=0;j<int(p.tracks.size());++j)
            if(p.tracks[j].type==TrackType::Audio || p.tracks[j].type==TrackType::Midi) lanes.push_back(j);
        const int n=int(lanes.size());
        btn({side+112,head+6,126,30},"+ Selection",A::CaptureScene,-1,false,mint,
            "Copy one selected Arrange clip per track to the first empty scene");
        if(w-side>1080) label("Select clips in Arrange    /    Arr copies to playhead",side+450,head+13,14,low,false,w-side-740);
        if(total>8) pages(w-131,head+48);
        else center("SCENES",{w-131,head+48,121,28},14,low);
        if(!n) center("Add an audio or MIDI track to begin",{side,head+85,w-side-142,140},17,text);
        s.channelsVisible=std::max(1,int((w-side-142)/117));
        if(n>s.channelsVisible) {
            btn({w-280,head+7,36,28},"<",A::MixScroll,-1);
            btn({w-238,head+7,36,28},">",A::MixScroll,1);
        }
        s.mixerTop=std::clamp(s.mixerTop,0,std::max(0,n-s.channelsVisible));
        const float cw=(w-side-142)/std::max(1,std::min(n,s.channelsVisible));
        float rh=std::min(96.f,(foot-head-145)/std::max(1,stop-start));
        for(int a=0;a<std::min(n,s.channelsVisible);++a) {
            int i=lanes[a+s.mixerTop]; auto& t=*s.track(i);
            float x=side+10+cw*a;
            zone({x,head+47,cw-5,foot-head-50},A::Track,i,-1,-1,"Select "+t.name);
            auto col=color(i);
            btn({x,head+47,cw-5,30},t.name,A::Track,i,s.row==i,col);
            stripButtons(i,x+4,foot-57,23);
            btn({x+cw-35,foot-57,26,20},"+",A::BrowseInsert,i,false,gold,"Insert on "+t.name);
            Rect volume{x+4,foot-32,cw-24,23};
            box(volume,desk,3);
            box({volume.x,volume.y,volume.w*std::clamp((e.stripValue(t,false)+60)/66,0.f,1.f),23},col.withAlpha(58),3);
            center(num(e.stripValue(t,false),1)+" dB",volume,14,col);
            zone(volume,A::Volume,i,-1,-1,"Drag track gain");
            meter({x+cw-15,foot-32,6,23},t);
            bool selected=std::any_of(s.clipSelection.begin(),s.clipSelection.end(),[&](auto key){return key.first==i;});
            for(int j=start;j<stop;++j) {
                Rect r{x,head+83+rh*(j-start),cw-5,rh-5};
                box(r,desk,4);
                const bool slotFocus=s.focus==Studio::Focus::Slot && s.slotRow==i && s.slotScene==j;
                const bool hover=r.contains(s.mx,s.my);
                if(j>=int(t.slots.size()) || !t.slots[j]) {
                    if(slotFocus)c.strokeRect(r,gold,1.5f);
                    if(selected || hover) {
                        if(hover) box(r,col.withAlpha(33),4);
                        center(hover && selected?"+ Clip":"+",r,15,hover?text:muted);
                    }
                    zone(r,A::CaptureSlot,i,j,-1,selected?"Copy selected Arrange clip to "+p.scenes[j]:
                         "Select a clip on "+t.name+" in Arrange first");
                    continue;
                }
                bool on=s.slots.count(i) && s.slots.at(i)==j;
                const bool queued=s.queuedSlots.count(i) && s.queuedSlots.at(i)==j;
                box(r,col.withAlpha(on?245:r.contains(s.mx,s.my)?110:55),4);
                c.glass(r,4,on?.68f:.35f);
                if(t.slots[j]->disabled)box(r,black.withAlpha(166),4);
                if(slotFocus){
                    c.strokeRect({r.x+.8f,r.y+.8f,r.w-1.6f,r.h-1.6f},gold,1.5f);
                    box({r.x+1,r.y+4,2,r.h-8},gold,1);
                }
                if(queued) {
                    c.strokeRect(r,gold,2);
                    const float cx=r.x+15,cy=r.y+r.h/2;
                    c.fillEllipse(cx,cy,8,8,gold);
                    c.line(cx,cy-5,cx,cy,black,1.6f);
                    c.line(cx,cy,cx+4,cy+2,black,1.6f);
                } else play({r.x+3,r.y+r.h/2-12,22,24},on?black:col);
                const float slotFont=r.w<132?14.f:15.f;
                if(!hover || r.w>150)label((t.slots[j]->disabled?S("Off  "):S{})+t.slots[j]->name,
                    r.x+27,r.y+(r.h-slotFont)*.5f-1,slotFont,on?black:col,true,r.w-(hover?96:30));
                zone(r,A::Slot,i,j,-1,(queued?"Cancel queued ":"Launch ")+t.name+" / "+p.scenes[j]);
                if(hover) {
                    btn({r.x+r.w-67,r.y+r.h/2-12,38,24},"Arr",A::SlotToArrange,i,false,mint,"Copy clip to Arrange at playhead",j,-1,13);
                    btn({r.x+r.w-26,r.y+r.h/2-12,23,24},"x",A::ClearSlot,i,false,coral,"Clear slot   /   Ctrl+Z to undo",j,-1,13);
                }
            }
        }
        for(int j=start;j<stop;++j) {
            const float y=head+83+rh*(j-start);
            if(!populated(j)) {center(p.scenes[j],{w-131,y,121,rh-5},14,muted);continue;}
            const bool queued=s.queuedScene==j;
            btn({w-131,y,79,rh-5},queued?"Queued":"> "+p.scenes[j],A::Scene,j,queued || s.scene==j,queued?gold:mint,
                (queued?"Cancel ":"Launch ")+p.scenes[j],-1,-1,14);
            btn({w-49,y,39,rh-5},"Arr",A::SceneToArrange,j,false,mint,"Copy whole scene to Arrange at playhead",-1,-1,13);
        }
    }
    #include "ui/MixPanel.inc"
    #include "ui/GuitarPanel.inc"
    #include "ui/VocalPanel.inc"
#include "ui/AssistantPanel.inc"
    #include "ui/DeviceMixer.inc"
    #include "ui/TagEditor.inc"
    void dropPreview() {
        if(s.libraryDrag && (s.view==View::Perform || s.view==View::Piano || s.view==View::Assistant)) {
            // During a drag expose channels in views without strips.
            const int n=int(p.tracks.size());
            const int shown=std::min(n,std::max(1,int((w-side-18)/108)-1));
            s.channelsVisible=shown;
            s.mixerTop=std::clamp(s.mixerTop,0,n-shown);
            const int first=s.mixerTop;
            const float stride=(w-side-18)/(shown+1);
            box({side,head,w-side,80},background);
            label("DROP ON A CHANNEL",side+12,head+8,14,lilac,true);
            if(n>shown) label("Scroll for more channels",side+195,head+8,14,low);
            for(int k=0;k<=shown;++k) {
                int index=k==shown?n:first+k;
                Rect dest{side+10+k*stride,head+32,stride-4,39};
                box(dest,raised,4);
                center(s.track(index)->name,dest,15,k==shown?gold:color(index));
                zone(dest,A::LibraryDrop,index);
            }
        }
        const auto site=s.deviceDrop();
        if(s.rackArea.contains(s.mx,s.my)) return;
        if(site.row<0) {
            if(s.libraryDrag) {
                const float length=std::clamp(c.textWidth(s.dragDeviceName,15,true)+42,110.f,310.f);
                Rect badge{std::clamp(s.mx+13,8.f,w-length-8),std::clamp(s.my-40,8.f,foot-40),length,32};
                box(badge,lilac,5);
                label("+  "+s.dragDeviceName,badge.x+10,badge.y+7,15,black,true,length-18);
            }
            return;
        }
        const auto rect=site.area;
        const auto tint=s.libraryDrag?lilac:s.deviceCopy?mint:gold;
        box(rect,tint.withAlpha(28),4);
        c.strokeRect({rect.x+1,rect.y+1,rect.w-2,rect.h-2},tint,2);
        if(site.marker>=0) box({rect.x+3,site.marker-1,rect.w-6,3},tint,1);
        const auto* t=s.track(site.row);
        const int slot=site.slot-(!s.libraryDrag && !s.deviceCopy && site.row==s.drag.row && site.slot>s.drag.index);
        const S msg=(s.libraryDrag?"Add "+s.dragDeviceName+" to ":s.deviceCopy?"Copy to ":"Move to ")+t->name+"   /   Slot "+num(slot+1);
        const float width=std::min(380.f,c.textWidth(msg,15,true)+32);
        Rect hint{std::clamp(s.mx+13,8.f,w-width-8),std::clamp(s.my-47,8.f,foot-40),width,34};
        box(hint,tint,6);
        label(msg,hint.x+13,hint.y+8,15,black,true,width-23);
    }
    void projectMenu() {
        s.targets.clear(); // Outside clicks dismiss this layer, never hit the arrangement.
        constexpr float width=646, left=222;
        const float height=std::max(288.f,48.f+43*s.recents.size());
        const float x=10,y=std::min(head-5,foot-height-8);
        box({x+2,y+5,width+2,height+2},black.withAlpha(132),9);
        box({x,y,width,height},edge,7);box({x+1,y+1,width-2,height-2},desk,6);
        box({x+left,y+12,1,height-24},edge);
        label("File",x+14,y+10,16,gold,true);
        label("Recent Projects",x+left+14,y+10,16,gold,true);
        auto item=[&](int i,const char* title,const char* key,A a) {
            Rect r{x+6,y+36+30*i,left-12,29};
            if(r.contains(s.mx,s.my)) box(r,raised,4);
            label(title,r.x+8,r.y+5,14,text);
            label(key,r.x+r.w-9-c.textWidth(key,12,false),r.y+7,12,low);
            zone(r,a,-1,-1,-1,title);
        };
        item(0,"New project","Ctrl+N",A::NewProject);
        item(1,"Open project","Ctrl+O",A::Open);
        item(2,"Previous save","",A::PreviousSave);
        item(3,"Save","Ctrl+S",A::Save);
        item(4,"Save as","Ctrl+Shift+S",A::SaveAs);
        item(5,"Save Portable Copy...","",A::PortableCopy);
        item(6,"Import WAV","",A::Import);
        item(7,"Export WAV","Ctrl+Shift+R",A::Export);
        if(s.recents.empty()) label("Open or save a project to see it here.",x+left+14,y+48,14,low);
        for(int i=0;i<int(s.recents.size());++i) {
            const auto& path=s.recents[i];
            const auto cut=path.find_last_of("/\\");
            Rect r{x+left+7,y+36+43*i,width-left-43,42};
            if(r.contains(s.mx,s.my)) box(r,raised,4);
            center(num(i+1),{r.x,r.y,25,42},13,muted);
            label(path.substr(cut+1),r.x+29,r.y+3,15,text,true,r.w-33);
            label(path.substr(0,cut),r.x+29,r.y+22,12,low,false,r.w-33);
            zone(r,A::OpenRecent,i,-1,-1,path);
            btn({r.x+r.w+2,r.y+8,25,25},"x",A::ForgetRecent,i,false,coral,
                "Remove from history only   /   Keep the project on disk",-1,-1,13);
        }
    }
    void draw() {
        s.pollLaunches();
        s.drumRows=false;
        s.rackArea={}; s.rackSlots=0;s.rackLead=s.rackTail=0;s.neighborWidth=0;
        s.targets.clear(); s.library={}; s.keys={}; s.dock={};
        c.begin(); c.clear(background);
        chrome();
        scopeStrip();
        songOverview();
        if(side) library(side);
        switch(s.view) {
            case View::Arrangement: arrangement(); break;
            case View::Session: clips(false); break;
            case View::Perform: clips(true); break;
            case View::Mixer: mixer(); break;
            case View::Device: case View::Browser: devices(); break;
            case View::Piano: piano(head,false); break;
            case View::Assistant: assistant(); break;
        }
        if(side) divider({side-4,head,8,foot-head},A::BrowserResize,true,"Resize library   /   Double-click to reset");
        footer();
        if(s.drag.action==A::RackDrag && s.movingDevice) dropPreview();
        if (s.pluginBrowserOpen) pluginBrowser();
        else if (s.midiBindingsOpen) midiMappings();
        else if (s.picking) picker();
        if(s.tagOpen) tagEditor();
        if(s.exportOpen) exportDialog();
        if(s.analysis.open) mixPanel();
        if(s.draggingMidi() || s.drag.action==A::MoveClip) midiDragOverlay();
        if(s.monitor.open) performancePanel();
        if(s.timeSelection.menu && s.view==View::Arrangement){
            auto& r=s.timeSelection;
            const float x=std::clamp(r.x,6.f,w-254),y=std::clamp(r.y,6.f,h-174);
            s.targets.clear();
            box({x-2,y+3,252,166},black.withAlpha(164),8);
            box({x,y,248,163},raised,7);
            label(position(r.first,p)+"   -   "+position(r.end,p),x+12,y+9,14,mint,true,224);
            btn({x+7,y+32,234,29},"Loop selection      Ctrl+L",A::LoopClip,-1,false,mint);
            btn({x+7,y+64,234,29},"Set punch in and out",A::PunchRange,0,false,coral);
            btn({x+7,y+96,234,29},"Set punch in at start",A::PunchRange,1);
            btn({x+7,y+128,234,29},"Set punch out at end",A::PunchRange,2);
        }
        if(s.fileMenu) projectMenu();
        if(s.headerPopup.open()) arrangePopup();
        if(f.prompt)f.prompt->paint(c,false);
        else markerHover();
        c.end();
    }
};
} // namespace
void paintScopeWindow(Canvas& c,const Frame& frame,int module,float mx,float my,bool full) {
    c.theme=frame.studio->theme;
    Desk(c,frame,true).scopeWindow(module,mx,my,full);
}
void paintFrame(Canvas& c,const Frame& frame) {
    c.theme=frame.studio->theme;
    Desk(c,frame).draw();
}
} // namespace ghovlz
