#include "ui/Automation.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ghovlz {
namespace {
using A=Action;
using Points=std::vector<AutoPoint>;
using Lanes=std::vector<Lane>;
constexpr double gap=1e-7;

std::string trackLane(const Track& track,int param) {
    return "track:"+track.id+(param?":pan":":gain");
}
auto findLane(Lanes& lanes,const std::string& id) {
    return std::find_if(lanes.begin(),lanes.end(),[&](const Lane& lane){return lane.id==id;});
}
auto lower(const Points& points,double q) {
    return std::lower_bound(points.begin(),points.end(),q,[](const AutoPoint& p,double t){return p.quarter<t;});
}
float interpolate(const Points& points,double q,bool discrete) {
    auto b=lower(points,q);
    if (b==points.end()) return points.back().value;
    if (b==points.begin() || b->quarter==q) return b->value;
    const auto& a=*(b-1);
    if (discrete) return a.value;
    const float f=float((q-a.quarter)/std::max(1e-9,b->quarter-a.quarter));
    return a.value+(b->value-a.value)*automationShape(f,a.curve);
}
std::string fit(Canvas& c,std::string str,float w,float size) {
    if (c.textWidth(str,size,true)<=w) return str;
    do {
        auto pos=str.size()-1;
        while (pos && (str[pos]&192)==128) --pos;
        str.resize(pos);
    } while (!str.empty() && c.textWidth(str+"...",size,true)>w);
    return str+"...";
}

struct LaneView {
    Studio& s;
    Rect area;
    Clip* clip;
    Lanes& lanes;
    std::string id,device,name,deviceId,key;
    int param=0;
    const Param* control=nullptr;
    float lo=-60,hi=6,base=0,neutral=0;
    int steps=0;
    bool db=true,pan=false,bypass=false,logarithmic=false;
    double origin,begin,end;

    LaneView(Studio& studio,int row,Rect r,const std::string& requested={}):s(studio),area(r),
        clip(s.clipAutomation && row==s.row?s.selected():nullptr),lanes(clip?clip->automation:s.p.automation),
        origin(clip?clip->startQ:0),begin(std::max(0.,s.left-origin)),end(s.left+s.span-origin) {
        if (clip) end=std::min(end,clip->lengthQ);
        auto* track=s.track(row);
        if (!track) return;
        param=s.automationParam;
        if (!requested.empty()) {
            if (requested==trackLane(*track,0)) param=0;
            else if (requested==trackLane(*track,1)) param=1;
            else if (requested.starts_with("device:")) param=2;
            else return;
        }
        if (param!=2) {
            id=trackLane(*track,param);
            pan=param==1;
            db=!pan;
            if (pan) {lo=-1;hi=1;}
            name=pan?"Pan":"Gain";
            base=pan?track->pan:track->volumeDb;
            return;
        }
        auto ds=std::find_if(track->devices.begin(),track->devices.end(),[&](const auto& d) {
            return requested.empty()?d.id==s.automationDevice:requested.starts_with("device:"+d.id+":");
        });
        if (ds==track->devices.end()) return;
        deviceId=ds->id;
        key=requested.empty()?s.automationKey:requested.substr(8+ds->id.size());
        if (key.empty()) return;
        device=ds->name.empty()?ds->type:ds->name;
        if(std::any_of(track->devices.begin(),track->devices.end(),[&](const auto& other){
            return other.id!=deviceId && (other.name.empty()?other.type:other.name)==device;
        }))device=std::to_string(1+int(ds-track->devices.begin()))+"  "+device;
        if (key=="@input" || key=="@output") {
            name=key=="@input"?"Input trim":"Output trim";
            lo=-36;hi=18;
            base=key=="@input"?ds->inputTrim:ds->outputTrim;
        } else if (key=="@bypass") {
            name="Bypass";
            db=false;bypass=true;
            lo=0;hi=1;steps=1;
            base=ds->bypass?1.f:0.f;
        } else {
            auto* d=s.e.device(ds->id);
            if (!d || !(control=d->find(key)) || control->maxV<=control->minV) return;
            name=control->name.empty()?key:control->name;
            if (ds->type=="arc") {
                if (key.starts_with("osc")) name="Osc "+key.substr(3,1)+" "+name;
                else if (key.starts_with("amp") || key.starts_with("mod") || key.starts_with("lfo"))
                    name=key.substr(0,3)+" "+name;
                else if (key.starts_with("fx") && !key.ends_with("on")) {
                    const char* fx[]={"Drive","Chorus","Delay","Verb"};
                    if (key[2]>='0' && key[2]<='3') name=std::string(fx[key[2]-'0'])+" "+name;
                } else if (key.ends_with("1") || key.ends_with("2")) {
                    if (!key.starts_with("fm")) name="F"+key.substr(key.size()-1)+" "+name;
                }
            } else if (ds->type=="eq" && key.back()>='1' && key.back()<='8')
                name="B"+key.substr(key.size()-1)+" "+name;
            db=false;lo=control->minV;hi=control->maxV;
            steps=control->steps();
            logarithmic=!steps && lo>0 && hi/lo>100;
            const auto stored=ds->params.find(key);
            base=stored==ds->params.end()?control->target.load():stored->second;
            neutral=base;
        }
        id="device:"+ds->id+":"+key;
    }

    float x(double q) const {return area.x+float((q+origin-s.left)/s.span)*area.w;}
    double time(float px,bool snap) const {
        const double q=s.left+s.span*(px-area.x)/area.w;
        return std::clamp((snap?s.snap(q):q)-origin,begin,end);
    }
    float y(float v) const {
        v=std::clamp(v,lo,hi);
        const float f=logarithmic?std::log(v/lo)/std::log(hi/lo):(v-lo)/(hi-lo);
        return area.y+8+(area.h-16)*(1-f);
    }
    float value(float py) const {
        const float f=std::clamp(1-(py-area.y-8)/(area.h-16),0.f,1.f);
        if (steps>0) return lo+(hi-lo)*(std::round(f*steps)/steps);
        if (lo<0 && hi>0 && std::abs(py-y(0))<1.5f) return 0;
        if (logarithmic) return std::clamp(lo*std::pow(hi/lo,f),lo,hi);
        const float v=lo+(hi-lo)*f;
        if (!control) return pan?std::round(v*100)/100:std::round(v*10)/10;
        return std::clamp(v,lo,hi);
    }
    std::string format(float v) const {
        char buf[64];
        if (bypass) return v>=.5f?"On":"Off";
        if (control && !control->choices.empty())
            return control->choices[std::clamp(int(std::round(v)),0,int(control->choices.size())-1)];
        if (db) std::snprintf(buf,sizeof buf,"%.1f dB",std::abs(v)<.05f?0.f:v);
        else if (pan) {
            if (std::abs(v)<.005f) return "Center";
            std::snprintf(buf,sizeof buf,"%.0f%% %c",std::abs(v)*100,v<0?'L':'R');
        } else if (lo==0 && hi==1 && !steps) std::snprintf(buf,sizeof buf,"%.1f%%",100*v);
        else std::snprintf(buf,sizeof buf,"%.5g",v);
        return buf;
    }
};

// Reduce the drawn portion in screen space. A held step needs only the first
// point of each run. A continuous line retains bends above one pixel of error.
void simplify(const LaneView& view,Points& points,const Points& stroke) {
    if (stroke.size()<3) return;
    auto bounds=std::minmax_element(stroke.begin(),stroke.end(),
        [](const auto& a,const auto& b){return a.quarter<b.quarter;});
    const int first=int(lower(points,bounds.first->quarter-gap)-points.begin());
    const int last=int(lower(points,bounds.second->quarter+gap)-points.begin())-1;
    if (last<=first+1) return;
    std::vector<bool> keep(last-first+1,false);
    keep.front()=keep.back()=true;
    if (view.steps) {
        for (int i=first+1;i<last;++i) keep[i-first]=points[i].value!=points[i-1].value;
    } else {
        std::vector<std::pair<int,int>> stack{{first,last}};
        while (!stack.empty()) {
            auto [l,r]=stack.back();
            stack.pop_back();
            const auto& a=points[l];
            const auto& b=points[r];
            float error=1.f;
            int split=-1;
            for (int i=l+1;i<r;++i) {
                const float f=float((points[i].quarter-a.quarter)/(b.quarter-a.quarter));
                const float delta=std::abs(view.y(points[i].value)-view.y(a.value+(b.value-a.value)*f));
                if (delta>error) {error=delta;split=i;}
            }
            if (split<0) continue;
            keep[split-first]=true;
            stack.emplace_back(l,split);
            stack.emplace_back(split,r);
        }
    }
    int out=first;
    for (int i=first;i<=last;++i) if (keep[i-first]) points[out++]=points[i];
    points.erase(points.begin()+out,points.begin()+last+1);
}
} // namespace

std::string automationLaneId(Studio& s,int row) {
    return LaneView(s,row,s.timeline).id;
}

std::vector<std::string> automationLaneOrder(Studio& s,int row) {
    std::vector<std::string> result;
    const auto current=automationLaneId(s,row);
    for (const auto& id:s.automationPins) {
        if (id.empty() || std::find(result.begin(),result.end(),id)!=result.end()) continue;
        if (id==current || LaneView(s,row,s.timeline,id).id==id) result.push_back(id);
    }
    if (!current.empty() && std::find(result.begin(),result.end(),current)==result.end())
        result.insert(result.begin(),current);
    return result;
}

void focusAutomationLane(Studio& s,const std::string& laneId) {
    if (laneId.empty()) return;
    const auto current=automationLaneId(s,s.row);
    if (laneId==current) return;
    const LaneView next(s,s.row,s.timeline,laneId);
    if (next.id.empty()) return;
    auto order=automationLaneOrder(s,s.row);
    if (std::find(order.begin(),order.end(),laneId)==order.end()) {
        auto old=std::find(order.begin(),order.end(),current);
        if (old!=order.end()) *old=laneId;
        else order.push_back(laneId);
    }
    // Focus changes never reorder or remove the other lanes during a drag.
    s.automationPins=std::move(order);
    s.automationParam=next.param;
    if (next.param==2) {
        s.automationDevice=next.deviceId;
        s.automationKey=next.key;
    }
    s.automationPoint=-1;
    s.automationFocus=true;
    s.noteFocus=false;
}

static void paintLane(Canvas& c,Studio& s,int row,Rect label,Rect area,Color tint,
                      const std::string& laneId,int index,bool focused) {
    const auto* track=s.track(row);
    if (!track || area.h<20 || area.w<16 || s.span<=0) return;
    const Color gold{248,187,97},dim{174,179,190},ink{12,15,19},edge{53,56,65},red{255,113,118};
    // Keep both extremes and their draggable points inside the divider bands.
    if(area.h>=32){area.y+=4;area.h-=8;}
    const LaneView view(s,row,area,laneId);
    const int param=view.param;
    const Color cyan=focused?Color{103,221,247}:param==1?Color{111,217,178}:param==2?Color{185,158,240}:Color{116,181,224};
    const auto lane=findLane(view.lanes,view.id);
    const bool active=lane!=view.lanes.end() && !lane->points.empty();
    const bool dragging=s.drag.action==A::AutomationPoint && s.drag.row==row && s.drag.laneId==view.id;
    const float right=area.x+area.w;
    const float l=std::clamp(view.x(view.begin),area.x,right);
    const float r=std::clamp(view.x(view.end),area.x,right);
    const bool visible=r>l && !view.id.empty();
    float reading=view.base;
    c.fillRect(area,cyan.withAlpha(focused?14:7));
    if (view.clip) {
        if (l>area.x) c.fillRect({area.x,area.y,l-area.x,area.h},ink.withAlpha(190));
        if (r<right) c.fillRect({r,area.y,right-r,area.h},ink.withAlpha(190));
        if (r>l) {
            c.fillRect({l,area.y,r-l,area.h},cyan.withAlpha(14));
            c.fillRect({l,area.y,1,area.h},cyan.withAlpha(125));
            c.fillRect({r-1,area.y,1,area.h},cyan.withAlpha(125));
        }
    }
    c.fillRect({area.x,area.y,area.w,1},edge);
    c.fillRect({area.x,area.y+area.h-1,area.w,1},edge);
    if (!visible) {
        c.drawText(view.id.empty()?"Choose a device parameter":"Selected clip outside view",
                   area.x+12,area.y+area.h*.5f-9,14,dim,true);
    } else {
        const Rect edit{l,area.y,r-l,area.h};
        if (view.lo<0 && view.hi>0) c.fillRect({l,view.y(0),r-l,1},cyan.withAlpha(66));
        std::string help=s.automationDraw?"Drag to draw freely":"Click to add a point";
        if (!view.steps) help+="   /   Alt+drag to bend a segment   /   Alt+double-click to straighten";
        s.targets.push_back({edit,A::AutomationLane,row,-1,param,help,view.id});
        auto inherited=findLane(s.p.automation,view.id);
        const bool ghost=!active && view.clip && inherited!=s.p.automation.end() && inherited->enabled && !inherited->points.empty();
        if (active || ghost) {
            const auto& pts=active?lane->points:inherited->points;
            const double offset=ghost?view.origin:0;
            reading=interpolate(pts,s.e.playhead()-view.origin+offset,view.steps!=0);
            auto first=lower(pts,view.begin+offset);
            auto last=first;
            float px=l,py=view.y(interpolate(pts,view.begin+offset,view.steps!=0));
            auto segment=[&](double q,float v,int i) {
                const float x=std::clamp(view.x(q-offset),l,r),y=view.y(v);
                const bool between=i>=0 && i+1<int(pts.size());
                const bool bend=between && dragging && s.drag.index==-2-i;
                const Color line=ghost?cyan.withAlpha(105):bend?gold:lane->enabled?cyan:dim;
                if (view.steps) {
                    c.line(px,py,x,py,line,2);
                    c.line(x,py,x,y,line,2);
                } else {
                    if (between && (view.logarithmic || pts[i].curve!=0)) {
                        const auto& a=pts[i];
                        const auto& b=pts[i+1];
                        for (float xx=px+2;xx<x;xx+=2) {
                            const double t=view.time(xx,false)+offset;
                            const float f=float((t-a.quarter)/std::max(gap,b.quarter-a.quarter));
                            const float yy=view.y(a.value+(b.value-a.value)*automationShape(f,a.curve));
                            c.line(px,py,xx,yy,line,2);
                            px=xx;py=yy;
                        }
                    }
                    c.line(px,py,x,y,line,2);
                }
                px=x;py=y;
            };
            for (;last!=pts.end() && last->quarter<=view.end+offset;++last)
                segment(last->quarter,last->value,int(last-pts.begin())-1);
            segment(view.end+offset,interpolate(pts,view.end+offset,view.steps!=0),int(last-pts.begin())-1);
            float lastX=l-20,lastY=0;
            if (active) for (auto it=first;it!=last;++it) {
                const int i=int(it-pts.begin());
                const float radius=std::min(5.f,(r-l)*.5f);
                const float x=r-l<10?(l+r)*.5f:std::clamp(view.x(it->quarter),l+5,r-5);
                const float y=view.y(it->value);
                const Rect hit{std::max(l,x-7),y-7,std::min(r,x+7)-std::max(l,x-7),14};
                // Keep dense recorded sweeps legible. Zoom reveals every handle.
                if(x-lastX<11 && std::abs(y-lastY)<11 && it+1!=last &&
                   !(focused && s.automationFocus && i==s.automationPoint)) continue;
                lastX=x;
                lastY=y;
                const bool hovered=hit.contains(s.mx,s.my);
                const bool selected=dragging?i==s.automationPoint:hovered || (focused && s.automationFocus && i==s.automationPoint);
                if (dragging?selected:hovered) reading=it->value;
                if (!dragging || s.drag.index!=-1 || selected) {
                    c.fillEllipse(x,y,radius,radius,ink);
                    float dot=radius*(selected?.9f:.7f);
                    c.fillEllipse(x,y,dot,dot,selected?gold:lane->enabled?cyan:dim);
                }
                s.targets.push_back({hit,A::AutomationPoint,row,i,param,view.format(it->value)+
                    (s.automationDraw?"   /   Drag to draw":"   /   Drag to move   /   Double-click to reset")+"   /   Right-click to delete",view.id});
            }
        } else {
            const float y=view.y(reading);
            for (float x=l;x<r;x+=11) c.fillRect({x,y-1,std::min(6.f,r-x),2},cyan.withAlpha(155));
        }
        if (!active && !edit.contains(s.mx,s.my) && r-l>165)
            c.drawText(view.clip?"No clip override":s.automationDraw?"Drag to draw":"Click to add a point",
                       l+10,view.y(reading)>area.y+area.h*.5f?area.y+7:area.y+area.h-24,14,dim,false);
        if (!dragging && !s.altDown && edit.contains(s.mx,s.my) && s.hit(s.mx,s.my).action==A::AutomationLane) {
            const float x=view.x(view.time(s.mx,!s.automationDraw));
            reading=view.value(s.my);
            c.fillRect({x,area.y+1,1,area.h-2},cyan.withAlpha(85));
            c.fillEllipse(x,view.y(reading),4,4,cyan.withAlpha(165));
        }
    }

    const auto touch=s.touchValues.find(view.id);
    const auto external=s.externalValues.find(view.id);
    const bool writing=s.automationArm && (touch!=s.touchValues.end() || external!=s.externalValues.end());
    if (writing) {
        reading=touch!=s.touchValues.end()?touch->second:external->second;
        const double play=s.e.playhead()-view.origin;
        if (visible) if (auto* trace=s.writePreview(view.id);trace && !trace->empty()) {
            auto point=lower(*trace,view.begin+view.origin);
            if (point!=trace->begin()) --point;
            for(;point!=trace->end() && point->quarter<=view.end+view.origin;++point) {
                if(point==trace->begin() || (point-1)->quarter<view.begin+view.origin) continue;
                c.line(view.x((point-1)->quarter-view.origin),view.y((point-1)->value),
                       view.x(point->quarter-view.origin),view.y(point->value),red,2.5f);
            }
        }
        if (visible && play>=view.begin && play<=view.end) {
            const float x=view.x(play),y=view.y(reading);
            c.fillEllipse(x,y,7,7,red.withAlpha(95));
            c.fillEllipse(x,y,4,4,red);
        }
    }
    c.fillRect(label,focused?Color{29,34,42}:Color{23,26,32});
    c.fillRect({label.x,label.y,3,label.h-1},writing?red:focused?tint:tint.withAlpha(100));
    c.fillRect({label.x,label.y+label.h-1,label.w,1},edge);
    const float top=label.y+(label.h-62)*.5f;
    const float left=label.x+10,space=label.w-20;
    const float toggleRight=left+space-(focused?0:26);
    const auto value=view.id.empty()?"":fit(c,view.format(reading),space*.46f,14);
    const float vw=c.textWidth(value,14,true);
    const auto valueColor=writing?red:dragging?gold:cyan;
    if (!focused) {
        s.targets.push_back({label,A::AutomationParam,row,-1,param,"Focus "+view.name+" automation",view.id});
        const Rect close{left+space-21,top+4,22,21};
        const bool hover=close.contains(s.mx,s.my);
        c.fillRoundRect(close,4,hover?edge:Color{36,40,47});
        for (int dir:{-1,1})
            c.line(close.x+7,close.y+10+dir*4,close.x+15,close.y+10-dir*4,hover?red:dim,1.6f);
        s.targets.push_back({close,A::HideLane,row,index,-1,"Hide lane and keep its envelope",view.id});
        const std::string heading=param==2?view.device:view.clip?"CLIP":"TRACK";
        c.drawText(fit(c,heading,space-(active?80:30),13),left,top+7,13,dim,true);
        c.drawText(fit(c,view.name,space-vw-6,14),left,top+34,14,Color{229,234,242},true);
        c.drawText(value,left+space-vw,top+34,14,valueColor,true);
    } else if (param==2 || active)
        c.drawText(fit(c,param==2?view.device:view.clip?"CLIP":"TRACK",space-54,13),left,top,13,dim,true);
    if(active) {
        const Rect toggle{toggleRight-48,top+(focused?-1:5),48,focused?17.f:19.f};
        c.fillRoundRect(toggle,3,lane->enabled?cyan.withAlpha(32):edge);
        c.drawText(lane->enabled?"Active":"Off",toggle.x+(lane->enabled?8:16),toggle.y+1,12,lane->enabled?cyan:dim,true);
        s.targets.push_back({toggle,A::EnableAutomation,row,-1,param,"Toggle this envelope without removing points",view.id});
    }
    if (!focused) return;
    const std::string title=param==2?(view.id.empty()?"Pick parameter":view.name):
        (active?view.name:view.clip?"CLIP AUTO":label.w<200?"AUTO":"AUTOMATION");
    const float yy=top+(param==2 || active?16:8);
    c.drawText(fit(c,title,space-vw-5,13),left,yy,13,param==2?Color{231,235,242}:dim,true);
    c.drawText(value,left+space-vw,yy,14,valueColor,true);
    const float width=(space-8)*.3f;
    for (int i=0;i<3;++i) {
        const Rect box{left+i*(width+4),top+36,i==2?space-2*(width+4):width,24};
        const bool selected=i==param;
        const std::string text=i==2?"Device":i?"Pan":"Gain";
        c.fillRoundRect(box,4,selected?cyan:box.contains(s.mx,s.my)?Color{63,70,81}:Color{41,45,54});
        c.drawText(text,box.x+(box.w-c.textWidth(text,13,true))*.5f,box.y+4,13,selected?ink:dim,true);
        if (!selected) {
            const auto other=findLane(view.lanes,i==2?"device:"+s.automationDevice+":"+s.automationKey:trackLane(*track,i));
            if (other!=view.lanes.end() && !other->points.empty())
                c.fillRect({box.x+5,box.y+22,box.w-10,2},cyan);
        }
        s.targets.push_back({box,i==2?A::BrowseAutomation:A::AutomationParam,row,-1,i==2?-1:i,
            i==2?"Choose device parameter or trim":"Show "+text+" automation",view.id});
    }
}

void paintAutomation(Canvas& c,Studio& s,int row,Rect label,Rect area,Color tint) {
    paintLane(c,s,row,label,area,tint,{},0,true);
}

void paintAutomationStack(Canvas& c,Studio& s,int row,Rect label,Rect area,Color tint,int visibleCount) {
    if (visibleCount<=0) return;
    const auto order=automationLaneOrder(s,row);
    if (order.empty()) return paintAutomation(c,s,row,label,area,tint);
    const int count=std::min(visibleCount,int(order.size()));
    const int first=std::clamp(s.automationFirst,0,int(order.size())-count);
    const auto focused=automationLaneId(s,row);
    auto slice=[&](Rect r,int index){
        if(s.detailSizes.size()==size_t(count)){
            float top=r.y;
            for(int j=0;j<index;++j)top+=s.detailSizes[j].height;
            return Rect{r.x,top,r.w,s.detailSizes[index].height};
        }
        const float y0=std::round(r.h*index/count);
        const float y1=std::round(r.h*(index+1)/count);
        return Rect{r.x,r.y+y0,r.w,y1-y0};
    };
    for (int n=0;n<count;++n) {
        const int index=first+n;
        paintLane(c,s,row,slice(label,n),slice(area,n),tint,order[index],index,order[index]==focused);
    }
}

static void commitAutomation(Studio& s) {
    s.e.publishAutomation();
    s.targets.clear();
}

void automationPress(Studio& s,const Target& target,float x,float y,bool twice,bool right) {
    const Target h=target;
    s.drag={};
    s.automationStroke.clear();
    s.automationChanged=false;
    const auto* track=s.track(h.row);
    if (!track || h.sub<0 || h.sub>2) return;
    if (h.row!=s.row) s.select(h.row);
    if (!h.laneId.empty()) focusAutomationLane(s,h.laneId);
    s.automationFocus=true;
    if (h.action==A::AutomationParam) {
        if (h.sub<2 && h.sub!=s.automationParam) s.revealLane(trackLane(*track,h.sub),false);
        return;
    }
    if (s.automationParam!=h.sub || (!h.laneId.empty() && automationLaneId(s,h.row)!=h.laneId)) return;
    s.automationPoint=-1;
    Rect area=h.box;
    if (h.action==A::AutomationPoint && !right)
        for (const auto& zone:s.targets)
            if (zone.action==A::AutomationLane && zone.row==h.row && zone.sub==h.sub &&
                (h.laneId.empty() || h.laneId==zone.laneId)) {
                area=zone.box;
                break;
            }
    // Clip hit targets cover only the clip. All time conversions use the full ruler.
    if (s.clipAutomation && s.selected() && s.timeline.w>0) {
        area.x=s.timeline.x;
        area.w=s.timeline.w;
    }
    const LaneView v(s,h.row,area);
    if (v.id.empty()) return;
    auto lane=findLane(v.lanes,v.id);
    int index=h.index;
    if (right) {
        if (h.action!=A::AutomationPoint || lane==v.lanes.end() || index<0 || index>=int(lane->points.size())) return;
        s.checkpoint();
        lane->points.erase(lane->points.begin()+index);
        if (lane->points.empty()) {
            v.lanes.erase(lane);
            s.status=v.clip?"Clip override removed":v.name+" restored";
        } else s.status="Automation point deleted";
        commitAutomation(s);
        return;
    }
    if (area.h<20 || area.w<=0 || v.end<=v.begin) return;
    if (s.altDown && !v.steps && lane!=v.lanes.end()) {
        auto& points=lane->points;
        const auto it=lower(points,v.time(x,false));
        if (it==points.begin() || it==points.end()) {s.status="Drag between two points to bend the curve";return;}
        index=int(it-points.begin())-1;
        auto& a=points[index];
        if (twice) {
            if (a.curve!=0) {s.checkpoint();a.curve=0;lane->enabled=true;commitAutomation(s);}
            s.status="Segment straightened";
            return;
        }
        s.automationBendStart=a.curve;
        s.automationBendY=y;
        index=-2-index;
    } else if (h.action==A::AutomationPoint && !s.automationDraw) {
        if (lane==v.lanes.end() || index<0 || index>=int(lane->points.size())) return;
        s.automationPoint=index;
        if (twice) {
            if (lane->points[index].value!=v.neutral) {
                s.checkpoint();
                lane->points[index].value=v.neutral;
                lane->enabled=true;
                s.status=v.name+" reset to "+v.format(v.neutral);
                commitAutomation(s);
            }
            return;
        }
    } else if (h.action==A::AutomationLane || h.action==A::AutomationPoint) {
        const AutoPoint point{v.time(x,!s.automationDraw),v.value(y)};
        if (lane==v.lanes.end()) {
            s.checkpoint();
            v.lanes.push_back({v.id,{point}});
            index=0;
            s.automationChanged=true;
        } else {
            auto& points=lane->points;
            const auto it=lower(points,point.quarter-gap);
            index=int(it-points.begin());
            if (it==points.end() || std::abs(it->quarter-point.quarter)>gap) {
                s.checkpoint();
                points.insert(it,point);
                s.automationChanged=true;
            } else if (it->value!=point.value || (s.automationDraw && it->curve!=0)) {
                s.checkpoint();
                points[index].value=point.value;
                if (s.automationDraw) points[index].curve=0;
                s.automationChanged=true;
            }
        }
        s.automationPoint=index;
        if (s.automationDraw) {
            s.automationStroke.push_back(point);
            index=-1;
        }
    } else return;
    s.drag={area,A::AutomationPoint,h.row,index,h.sub,{},v.id};
}

void automationMove(Studio& s,float x,float y) {
    const auto& drag=s.drag;
    if (drag.action!=A::AutomationPoint || drag.box.h<20 || drag.box.w<=0) return;
    const LaneView v(s,drag.row,drag.box);
    if (v.id.empty() || drag.laneId!=v.id || v.end<=v.begin) return;
    auto lane=findLane(v.lanes,v.id);
    if (lane==v.lanes.end()) return;
    auto& points=lane->points;
    const int i=drag.index;
    if (i<=-2) {
        const int k=-2-i;
        if (k+1>=int(points.size())) return;
        auto& point=points[k];
        const float sign=point.value>points[k+1].value?-1.f:1.f;
        const float bend=std::clamp(s.automationBendStart+sign*(y-s.automationBendY)/(drag.box.h*.65f),-1.f,1.f);
        if (bend==point.curve) return;
        if (!s.automationChanged) s.checkpoint();
        point.curve=bend;
        s.automationChanged=true;
        s.status="Curve   "+std::to_string(int(std::round(bend*100)))+"%   /   Alt+double-click to straighten";
        return;
    }
    const float val=v.value(y);
    double q=v.time(x,i>=0 && !s.altDown);
    if (i==-1) {
        if (s.automationStroke.empty()) return;
        const auto last=s.automationStroke.back();
        const bool replace=std::abs(v.x(last.quarter)-v.x(q))<1.f;
        if (replace && val==last.value) return;
        if (!s.automationChanged) s.checkpoint();
        // Replace only the part swept by this sample, including on reversal.
        const double a=std::min(last.quarter,q),b=std::max(last.quarter,q);
        auto from=lower(points,a+(!replace && q>last.quarter?gap:-gap));
        auto to=lower(points,b+(!replace && q<last.quarter?-gap:gap));
        const int idx=int(from-points.begin());
        if (from<to) points.erase(from,to);
        const AutoPoint sample{q,val};
        points.insert(points.begin()+idx,sample);
        if (replace) s.automationStroke.back()=sample;
        else s.automationStroke.push_back(sample);
        s.automationPoint=idx;
    } else {
        if (i>=int(points.size())) return;
        auto& point=points[i];
        if ((i>0 && q<=points[i-1].quarter+gap) ||
            (i+1<int(points.size()) && q>=points[i+1].quarter-gap)) q=point.quarter;
        if (point.value==val && std::abs(point.quarter-q)<gap) return;
        if (!s.automationChanged) s.checkpoint();
        point.quarter=q;
        point.value=val;
    }
    s.automationChanged=true;
    s.status=v.name+"   "+v.format(val);
}

void automationRelease(Studio& s) {
    if (!s.automationStroke.empty()) {
        const LaneView v(s,s.drag.row,s.drag.box);
        auto lane=findLane(v.lanes,v.id);
        if (s.automationChanged && lane!=v.lanes.end() && v.id==s.drag.laneId) {
            simplify(v,lane->points,s.automationStroke);
            const auto& points=lane->points;
            auto it=lower(points,s.automationStroke.back().quarter-gap);
            s.automationPoint=it==points.end() || std::abs(it->quarter-s.automationStroke.back().quarter)>gap?
                -1:int(it-points.begin());
        }
        s.automationStroke.clear();
    }
    if (!s.automationChanged) return;
    const LaneView v(s,s.drag.row,s.drag.box);
    auto lane=findLane(v.lanes,v.id);
    if(lane!=v.lanes.end()) lane->enabled=true;
    s.automationChanged=false;
    commitAutomation(s);
}
} // namespace ghovlz
