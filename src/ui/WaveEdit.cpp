#include "ui/WaveEdit.h"
#include "ui/Studio.h"
#include "dsp/ArcTables.h"
#include <algorithm>
#include <cmath>
#include <filesystem>

namespace ghovlz {
namespace {
using S=std::string;
using A=Action;
int customId(){return arcCustomTable;}
S prefix(int osc){return "osc"+std::to_string(osc+1);}
float clamp01(float f){return std::clamp(f,0.f,1.f);}
float grid(float x,int cells){return cells>0?std::round(x*cells)/cells:x;}
int wrap(int n,int size){return (n%size+size)%size;}
int step(int at,int dir,std::initializer_list<int> values) {
    auto it=std::find(values.begin(),values.end(),at);
    return values.begin()[wrap(int(it-values.begin())+dir,int(values.size()))];
}
void position(Studio& s,WaveEdit& w) {
    if(auto* d=s.e.device(s.arcId)) {
        if(auto* param=d->find(prefix(w.osc)+"pos")) {
            float v=float(w.frame)/255;
            if(std::abs(param->target.load()-v)>1e-6f) s.stepParameter(s.editorRow(),*d,*param,v);
        }
    }
}
bool commit(Studio& s,WaveEdit& w,WaveTable next,int index=-1) {
    if(s.e.recording() || s.arcId!=w.id) return false;
    auto* state=s.p.findDevice(w.id);
    auto* d=s.e.device(w.id);
    if(!d || !state || d->type!="arc" || next.keys.empty()) return false;
    auto& slot=w.custom[w.osc];
    std::swap(slot,next);
    auto encoded=encodeWaveTables(w.custom);
    if(encoded.empty() || !loadArcTables(*d,encoded)) {
        std::swap(slot,next);
        w.dirty=true;w.message="Unable to compile table. Previous audio kept.";
        return false;
    }
    s.checkpoint();
    state->state=std::move(encoded);
    const auto id=prefix(w.osc);
    s.e.setDeviceParam(w.id,id+"table",float(customId()));
    s.e.setDeviceParam(w.id,id+"wave",4);
    if(index>=0) w.select(index);
    s.e.setDeviceParam(w.id,id+"pos",w.frame/255.f);
    w.table=customId();w.stackDirty=w.dirty=true;
    w.message="Custom table   /   "+std::to_string(slot.keys.size())+" keys";
    s.arcPreset=-1;
    return true;
}
void enable(Studio& s,int osc,int table=-1) {
    if(osc<0 || osc>=3) return;
    auto* d=s.e.device(s.arcId);
    if(!d || d->type!="arc") return;
    const auto id=prefix(osc);
    if(d->get(id+"wave")!=4 || (table>=0 && int(d->get(id+"table"))!=table)) {
        s.checkpoint();
        s.e.setDeviceParam(s.arcId,id+"wave",4);
        if(table>=0) s.e.setDeviceParam(s.arcId,id+"table",float(table));
    }
    if(s.wt) {s.wt->table=-1;s.wt->message.clear();}
    s.wtOsc=osc;s.arcPage=4;
    waveEdit(s);
}
void range(const WaveEdit& w,int& a,int& b) {
    a=b=w.frame;
    if(w.scope==1) {a=std::min(w.anchor,w.frame);b=std::max(w.anchor,w.frame);}
    if(w.scope==2) {a=0;b=255;}
}
#include "ui/WaveModifierActions.inc"
#include "ui/EnvelopeFitActions.inc"
void sampleToFit(Studio& s,WaveEdit& w,const S& path,double startMs,double endMs) {
    fitFile(s,w,path,startMs,endMs);
}
#include "ui/WaveSampleActions.inc"

bool editSourceReady(WaveEdit& w) {
    if(w.data().modifiers.empty() || w.data().editSource) return true;
    w.menu=3;w.message="Choose Edit source or Flatten in Layers first";
    return false;
}
void manipulate(Studio& s,WaveEdit& w,WT cmd,int arg,int dir) {
    if(!editSourceReady(w)) return;
    auto t=w.data();
    auto& keys=t.keys;
    const int f=w.frame;
    int next=f,lo,hi;range(w,lo,hi);
    const auto at=[&](int i){return sampleWaveFrame(w.data(),i);};
    if(cmd==WT::Shape) keys[f]=basicWave(arg);
    else if(cmd==WT::Morph) t.morph=wrap(t.morph+dir,4);
    else if(cmd==WT::Clear) keys[f]={};
    else if(cmd==WT::Key) keys[f]=w.frameData;
    else if(cmd==WT::Paste) {
        if(!w.copied) {w.message="Copy a frame first";return;}
        keys[f]=w.clipboard;
    } else if(cmd==WT::Remove) {
        keys.erase(keys.lower_bound(lo),keys.upper_bound(hi));
        if(keys.empty()) {w.message="Keep at least one key";return;}
    } else if(cmd==WT::Move) {
        if(w.anchor==f || !keys.contains(w.anchor) || keys.contains(f)) {w.message="Shift-select a free destination from a key";return;}
        keys[f]=keys.at(w.anchor);keys.erase(w.anchor);w.anchor=f;
    } else if(cmd==WT::Duplicate) {
        for(int n=1;n<256;++n) {
            int dest=wrap(f+dir*n,256);
            if(!keys.contains(dest)) {next=dest;break;}
        }
        if(next==f) {w.message="All frame slots have keys";return;}
        keys[next]=w.frameData;
    } else if(cmd==WT::ReverseKeys) {
        std::map<int,WaveFrame> rev;
        for(auto& [k,frame]:keys) rev.emplace(255-k,std::move(frame));
        keys=std::move(rev);next=255-f;
    } else if(cmd==WT::Apply || cmd==WT::Render || cmd==WT::Generate) {
        if(cmd==WT::Generate) {
            // Generate 17 evenly spaced keys across the selection, including both endpoints.
            if(lo==hi && !w.scope) {lo=0;hi=255;}
            keys.erase(keys.lower_bound(lo),keys.upper_bound(hi));
            const int steps=std::max(1,std::min(16,hi-lo));
            for(int n=0;n<=steps;++n) {
                int i=lo+((hi-lo)*n+steps/2)/steps;
                if(!waveFormula(w.formula,i/255.f,keys[i],w.message)) return;
            }
        } else {
            if(cmd==WT::Render && !w.scope) {lo=0;hi=255;}
            const bool ramp=cmd==WT::Apply && w.sweep && lo<hi;
            for(int i=lo;i<=hi;++i) {
                if(cmd==WT::Apply && w.scope && !keys.contains(i) && i!=lo && i!=hi &&
                   (!ramp || (i-lo)%std::max(1,(hi-lo)/32))) continue;
                auto frame=at(i);
                if(cmd==WT::Apply) processWaveFrame(frame,WaveOp(w.effect),ramp?std::lerp(w.amount,w.endAmount,float(i-lo)/(hi-lo)):w.amount);
                keys[i]=frame;
            }
        }
    } else return;
    commit(s,w,std::move(t),next);
}
} // namespace

const WaveTable& WaveEdit::data() const {
    if(table==customId() && !custom[osc].keys.empty()) return custom[osc];
    return arcFactoryTable(table==customId()?0:std::max(0,table));
}
void WaveEdit::select(int f) {
    f=std::clamp(f,0,255);
    if(f!=frame) {frame=f;dirty=true;}
}
void WaveEdit::update() {
    if(dirty) {
        frameData=sampleWaveFrame(data(),frame);spectrum=waveSpectrum(frameData);
        dirty=false;
    }
    if(stackDirty && (view || ghost)) {
        layerKey={};
        for(int i=0;i<int(slices.size());++i) slices[i]=sampleWaveFrame(data(),int(std::round(i*255./(slices.size()-1))));
        stackDirty=false;
    }
}
WaveEdit& waveEdit(Studio& s) {
    if(!s.wt || s.wt->id!=s.arcId) {
        s.wt=std::make_shared<WaveEdit>();
        s.wt->id=s.arcId;
        if(auto* d=s.p.findDevice(s.arcId);d && !d->state.empty() && !decodeWaveTables(d->state,s.wt->custom))
            s.wt->message="Could not read saved table";
    }
    auto& w=*s.wt;
    if(s.drag.action!=A::WaveEdit) if(auto* d=s.e.device(s.arcId)) {
        const auto id=prefix(s.wtOsc);
        int table=std::clamp(int(std::round(d->find(id+"table")->target.load())),0,int(arcTableNames().size())-1);
        if(w.osc!=s.wtOsc || w.table!=table) {
            w.osc=s.wtOsc;w.table=table;w.stackDirty=w.dirty=true;
        }
        w.select(int(std::lround(255*d->find(id+"pos")->target.load())));
        if(w.scope!=1) w.anchor=w.frame;
    }
    w.update();
    return w;
}
void wavePatchChanged(Studio& s,bool history) {
    if(history && s.wt && s.wt->id==s.arcId && s.editorSlot()>=0) {
        auto& w=*s.wt;
        w.custom={};w.stackDirty=w.dirty=true;
        w.typing=w.replace=w.drawn=false;w.menu=0;w.message.clear();
        w.modifierPicker=false;w.modifierDrag=-1;
        if(auto* state=s.p.findDevice(s.arcId);state && !state->state.empty() && !decodeWaveTables(state->state,w.custom))
            w.message="Could not read saved table";
    } else s.wt.reset();
    auto* d=s.e.device(s.arcId);
    if(!d || d->type!="arc") return;
    if(history && d->find(prefix(s.wtOsc)+"wave")->target.load()==4) return;
    for(int i=0;i<3;++i) {
        if(d->find(prefix(i)+"wave")->target.load()==4) {s.wtOsc=i;return;}
    }
    s.wtOsc=0;
    if(s.arcPage==4) s.arcPage=0;
}
void waveText(Studio& s,const std::string& text) {
    if(!s.wt || !s.wt->typing) return;
    auto& w=*s.wt;
    if(w.replace) {w.formula.clear();w.replace=false;}
    for(unsigned char c:text) if(c>=32 && c<127 && w.formula.size()<512) w.formula+=char(c);
}
void wavePress(Studio& s,const Target& h,bool right,bool shift) {
    if(s.arcId.empty() || s.editorSlot()<0) return;
    const auto cmd=WT(h.row);
    if(s.e.recording()) {s.status="Stop recording before editing wavetables";return;}
    if(s.wt && s.wt->sample.playing!=SliceOp::None && cmd!=WT::SliceTool) {
        s.e.stopPreview();s.wt->sample.playing=SliceOp::None;
    }
    if(cmd==WT::Open || cmd==WT::Select) {enable(s,h.index);if(s.wt) s.wt->menu=0;return;}
    if(s.arcPage!=4 && cmd!=WT::Analyze && cmd!=WT::FitTool) return;
    if(cmd==WT::Undo || cmd==WT::Redo) {s.run(cmd==WT::Undo?A::Undo:A::Redo);return;}
    auto& w=waveEdit(s);
    int dir=right?-1:1;
    int j=h.index;
    w.message.clear();
    if(cmd==WT::Analyze || cmd==WT::FitTool) {fitPress(s,w,h);return;}
    int showing=w.menu;w.menu=0;
    if(cmd!=WT::Modifier) w.modifierPicker=false;
    switch(cmd) {
        case WT::Modifiers:w.menu=showing==3?0:3;break;
        case WT::Modifier:waveModifierAction(s,w,h,right);break;
        case WT::Slice:w.menu=showing==4?0:4;break;
        case WT::SliceTool:samplePress(s,w,h,right,shift);break;
        case WT::Browse:w.menu=showing==1?0:1;break;
        case WT::Pick:if(j>=0 && j<int(arcTableNames().size())) enable(s,w.osc,j);break;
        case WT::ChooseFX:w.menu=showing==2?0:2;break;
        case WT::SetFX:if(j>=0 && j<=int(WaveOp::Sync)) w.effect=j;break;
        case WT::Sweep:w.sweep=!w.sweep;if(w.sweep && !w.scope) w.scope=2;break;
        case WT::Factory: {
            const int stepDir=j==-1?-dir:dir;
            int next=wrap(w.table+stepDir,int(arcTableNames().size()));
            if(next==customId() && w.custom[w.osc].keys.empty()) next+=stepDir;
            enable(s,w.osc,next);
            break;
        }
        case WT::Wobble:
            s.applyPresetValues(s.arcId,arcWobblePatch().params);
            if(auto* d=s.p.findDevice(s.arcId)) d->name="ARC / "+arcWobblePatch().name;
            s.wtOsc=0;s.arcPage=4;break;
        case WT::Copy:w.clipboard=w.frameData;w.copied=true;w.message="Frame copied";break;
        case WT::Prev:case WT::Next: {
            auto& keys=w.data().keys;
            if(keys.empty()) break;
            if(cmd==WT::Next) {
                auto i=keys.upper_bound(w.frame); w.select((i==keys.end()?keys.begin():i)->first);
            } else {
                auto i=keys.lower_bound(w.frame); w.select(std::prev(i==keys.begin()?keys.end():i)->first);
            }
            position(s,w);break;
        }
        case WT::View:w.view=!w.view;break;
        case WT::Ghost:w.ghost=!w.ghost;break;
        case WT::Expand:w.expanded=!w.expanded;break;
        case WT::Shade:w.shade=wrap(w.shade+dir,3);w.ghost=true;break;
        case WT::Scope:w.scope=wrap(w.scope+dir,3);w.anchor=w.frame;break;
        case WT::Tool:w.tool=j;w.view=0;break;
        case WT::Snap:w.snap=step(w.snap,dir,{0,4,8,16,32,64,128});break;
        case WT::GridY:w.gridY=step(w.gridY,dir,{0,2,4,8,16,32});break;
        case WT::Zoom:w.zoom=step(w.zoom,dir,{1,2,4,8,16});w.pan=0;break;
        case WT::Pan:w.pan=wrap(w.pan+j,w.zoom);break;
        case WT::Harmonics:w.harmonics=step(w.harmonics,dir,{16,32,64,128,256,512,1024});w.firstBin=1;break;
        case WT::Scroll:w.firstBin=1+wrap(w.firstBin-1+j*w.harmonics,1024);break;
        case WT::Process:w.effect=wrap(w.effect+dir,int(WaveOp::Sync)+1);break;
        case WT::Formula:w.typing=true;w.replace=true;break;
        case WT::ImportMode:w.mode=wrap(w.mode+dir,4);break;
        case WT::Period:w.period=step(w.period,dir,{32,64,128,256,512,1024,2048,4096,8192,16384});break;
        case WT::Import:s.request=A::WaveImport;break;
        case WT::Export:s.request=A::WaveExport;break;
        case WT::Single:s.request=A::WaveCycle;break;
        case WT::Amplitude:case WT::Phase:case WT::Draw:case WT::Timeline:case WT::Amount:case WT::FadeEnd:case WT::Brush:case WT::Stack:
            if((cmd==WT::Draw || cmd==WT::Amplitude || cmd==WT::Phase) && !editSourceReady(w)) return;
            w.drawn=false;w.before=w.frameData;w.erase=right;
            if(cmd==WT::Timeline || cmd==WT::Stack) {
                w.originalPosition=s.e.device(s.arcId)->find(prefix(w.osc)+"pos")->target.load();
                if(shift) {if(w.scope!=1) w.anchor=w.frame;w.scope=1;}
                else if(w.scope!=1) w.anchor=w.frame;
            }
            s.drag=h;waveMove(s,s.mx,s.my);break;
        default:manipulate(s,w,cmd,j,dir);break;
    }
}
void waveMove(Studio& s,float x,float y) {
    if(!s.wt) return;
    auto& w=*s.wt;
    const auto r=s.drag.box;
    const auto cmd=WT(s.drag.row);
    float u=clamp01((x-r.x)/std::max(1.f,r.w)),v=clamp01((y-r.y)/std::max(1.f,r.h));
    if(cmd==WT::Modifier) {w.modifierValue=u;return;}
    if(cmd==WT::SliceTool) {sampleMove(w,s.drag.index,u);return;}
    if(cmd==WT::FitTool) {fitMove(s,w,x,y);return;}
    if(cmd==WT::Amount) {w.amount=u;return;}
    if(cmd==WT::FadeEnd) {w.endAmount=u;return;}
    if(cmd==WT::Brush) {w.brush=.001f+u*.124f;return;}
    if(cmd==WT::Timeline || cmd==WT::Stack) {
        w.select(int(std::lround(255*(cmd==WT::Stack?1-v:u))));
        if(auto* d=s.e.device(w.id)) d->find(prefix(w.osc)+"pos")->target.store(w.frame/255.f);
        w.update();return;
    }
    if(cmd==WT::Phase || cmd==WT::Amplitude) u=clamp01((u*w.harmonics-.5f)/(w.harmonics-1));
    if(cmd==WT::Draw) {
        u=(w.pan+u)/w.zoom;
        u=grid(u,w.snap);v=grid(v,w.gridY);
    }
    if(!w.drawn) {w.previousX=w.startX=u;w.previousY=w.startY=v;w.drawn=true;}
    auto stroke=[&](int n,float x0,float y0,auto paint) {
        int a=int(std::round(x0*(n-1))),b=int(std::round(u*(n-1)));
        for(int i=std::min(a,b);i<=std::max(a,b);++i) paint(i,a==b?v:std::lerp(y0,v,float(i-a)/float(b-a)));
    };
    if(cmd==WT::Draw) {
        const bool line=w.tool==1 || w.tool==3 || w.tool==4;
        if(line) w.frameData=w.before;
        stroke(2048,line?w.startX:w.previousX,line?w.startY:w.previousY,[&](int i,float t) {
            float a=w.erase?0.f:1-2*t;
            if(w.tool==2) {
                const int b=std::max(2,int(w.brush*2048));
                for(int z=std::max(0,i-b);z<=std::min(2047,i+b);++z) {
                    float amt=1-std::abs(z-i)/float(b);
                    w.frameData[z]=std::lerp(w.frameData[z],a,amt*amt*.65f);
                }
                return;
            }
            if(w.tool>=3 && !w.erase) {
                float phase=(i/2047.f-w.startX)/(u==w.startX?1.f:u-w.startX);
                float interp=w.tool==3?.5f-.5f*std::cos(phase*3.14159265f):float(phase>.5f);
                a=1-2*std::lerp(w.startY,v,interp);
            }
            w.frameData[i]=a;
        });
        w.spectrum=waveSpectrum(w.frameData);
    } else {
        stroke(w.harmonics,w.previousX,w.previousY,[&](int i,float t) {
            int h=w.firstBin+i;
            if(cmd==WT::Amplitude) w.spectrum.amplitude[h]=w.erase?0.f:(1-t)*(1-t);
            else w.spectrum.phase[h]=w.erase?0.f:(.5f-t)*6.2831853f;
        });
        w.frameData=waveFromSpectrum(w.spectrum);
    }
    w.previousX=u;w.previousY=v;
}
void waveRelease(Studio& s) {
    if(!s.wt || s.arcId!=s.wt->id) return;
    auto& w=*s.wt;
    auto cmd=WT(s.drag.row);
    if(cmd==WT::Modifier) {waveModifierRelease(s,w);return;}
    if(cmd==WT::SliceTool) {sampleRelease(w);return;}
    if(cmd==WT::FitTool) {fitRelease(w);return;}
    if(cmd==WT::Timeline || cmd==WT::Stack) {
        auto* d=s.e.device(w.id);
        auto* state=s.p.findDevice(w.id);
        if(!d || !state) return;
        const S key=prefix(w.osc)+"pos";
        d->find(key)->target.store(w.originalPosition);
        position(s,w);
    } else if(w.drawn) {
        auto t=w.data();
        t.keys[w.frame]=w.frameData;
        commit(s,w,std::move(t));
        w.drawn=false;
    }
}
void waveWheel(Studio& s,const Target& target,int steps,bool shift) {
    if(!steps || s.arcPage!=4 || s.editorSlot()<0 || s.e.recording() || s.drag.action!=A::None) return;
    auto& w=waveEdit(s);
    int dir=steps>0?1:-1;
    switch(WT(target.row)) {
        case WT::SliceTool:sampleWheel(w,target.index,dir,shift);break;
        case WT::Amplitude:case WT::Phase: {
            if(shift) w.firstBin=std::clamp(w.firstBin-dir*w.harmonics,1,1025-w.harmonics);
            else {
                auto where=clamp01((s.mx-target.box.x)/target.box.w);
                int harmonic=w.firstBin+int(w.harmonics*where);
                w.harmonics=std::clamp(dir>0?w.harmonics/2:w.harmonics*2,16,1024);
                w.firstBin=1+std::clamp((harmonic-1)/w.harmonics,0,1024/w.harmonics-1)*w.harmonics;
            }
            break;
        }
        case WT::Draw:
            if(shift) w.pan=std::clamp(w.pan-dir,0,w.zoom-1);
            else {
                float point=(w.pan+clamp01((s.mx-target.box.x)/target.box.w))/w.zoom;
                w.zoom=std::clamp(dir>0?w.zoom*2:w.zoom/2,1,16);
                w.pan=std::clamp(int(point*w.zoom),0,w.zoom-1);
            }
            break;
        case WT::Timeline:case WT::Stack:w.select(w.frame+dir*(shift?8:1));position(s,w);break;
        default:break;
    }
}
bool waveFile(Studio& s,Action a,const std::string& path) {
    if(s.editorSlot()<0 || s.e.recording() || path.empty()) return false;
    if(s.arcPage!=4 && !(s.wt && s.wt->id==s.arcId && s.wt->menu==5 && a==A::WaveImport)) return false;
    auto& w=waveEdit(s);
    auto file=std::filesystem::u8path(path);
    bool ok=false;
    if(a==A::WaveImport && w.menu==4) return sampleFile(s,w,file);
    if(a==A::WaveImport && w.menu==5) return fitFile(s,w,path);
    if(a==A::WaveImport) {
        if(w.mode==int(WaveImport::Single) && !editSourceReady(w)) return false;
        WaveTable t;
        if(importWaveFile(file,WaveImport(w.mode),w.period,t,w.message)) {
            const int at=t.keys.empty()?0:t.keys.begin()->first;
            if(w.mode==int(WaveImport::Single) && !t.keys.empty()) {
                auto combined=w.data();
                combined.keys[w.frame]=t.keys.begin()->second;
                ok=commit(s,w,std::move(combined));
            } else ok=commit(s,w,std::move(t),at);
        }
    } else if(a==A::WaveExport || a==A::WaveCycle) {
        ok=exportWaveFile(file,w.data(),a==A::WaveCycle?w.frame:-1,w.message);
        if(ok) w.message=a==A::WaveCycle?"Exported single cycle":"Exported 256 frames";
    }
    s.status=w.message;
    return ok;
}
} // namespace ghovlz
