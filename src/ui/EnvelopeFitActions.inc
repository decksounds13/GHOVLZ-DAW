// Included in WaveEdit.cpp's private helpers.
bool fitSelection(EnvelopeFitUI& ui) {
    ui.message.clear();
    ui.valid=fitEnvelope(ui.source,ui.result,ui.message,ui.first,ui.last,ui.band);
    return ui.valid;
}
bool fitFile(Studio& s,WaveEdit& w,const std::string& path,double startMs=0,double endMs=-1) {
    EnvelopeFitUI next;
    w.menu=5;
    if(!readEnvelopeSource(path,next.source,next.message) || !std::isfinite(startMs) || !std::isfinite(endMs)) {
        s.status=w.fit.message=next.message.empty()?"Invalid selection":next.message;
        return false;
    }
    const int n=next.source.lengthMs();
    next.first=int(std::clamp(std::round(startMs),0.,double(n-16)));
    next.last=endMs<0?n:int(std::clamp(std::round(endMs),double(next.first+16),double(n)));
    next.name=path.substr(path.find_last_of("/\\")+1);
    w.fit=std::move(next);
    const bool ok=fitSelection(w.fit);
    s.status=ok?"Envelope measured   /   "+w.fit.name:w.fit.message;
    return ok;
}
void fitMove(Studio& s,WaveEdit& w,float x,float y) {
    auto& ui=w.fit;
    const auto r=s.drag.box;
    if(ui.handle<0 || r.w<=0 || r.h<=0) return;
    const float u=clamp01((x-r.x)/r.w),v=clamp01(1-(y-r.y)/r.h);
    if(s.drag.index==int(FitAction::Region)) {
        const int n=ui.source.lengthMs(),ms=int(std::round(u*n));
        if(ui.handle==0) ui.first=std::clamp(ms,0,ui.last-16);
        else ui.last=std::clamp(ms,ui.first+16,n);
        return;
    }
    auto& f=ui.result;
    const float ms=u*(ui.last-ui.first);
    const float peak=f.onsetMs+f.attackMs,gate=f.onsetMs+f.gateMs,end=gate+f.releaseMs;
    switch(ui.handle) {
        case 0:
            f.onsetMs=std::clamp(ms,std::max(0.f,peak-6000.f),std::max(0.f,peak-.5f));
            f.attackMs=peak-f.onsetMs;
            f.gateMs=gate-f.onsetMs;
            break;
        case 1:f.attackMs=std::clamp(ms-f.onsetMs,.5f,std::clamp(f.gateMs,.5f,6000.f));break;
        case 2:f.decayMs=std::clamp(ms-peak,1.f,6000.f);f.sustain=v;break;
        case 3:{
            const float next=std::clamp(ms,std::max(peak,end-10000.f),std::max(peak,end-2));
            f.gateMs=next-f.onsetMs;
            f.releaseMs=end-next;
            break;
        }
        case 4:f.releaseMs=std::clamp(ms-gate,2.f,10000.f);break;
    }
    ui.message="Manual fit   /   Release to update the error";
}
void fitRelease(WaveEdit& w) {
    auto& ui=w.fit;
    if(ui.handle<0) return;
    if(ui.selecting) {ui.selecting=false;fitSelection(ui);}
    else if(ui.valid) {ui.result.measureError();ui.message="Manual fit   /   Refit restores the estimate";}
    ui.handle=-1;
}
void fitPress(Studio& s,WaveEdit& w,const Target& h) {
    auto& ui=w.fit;
    if(WT(h.row)==WT::Analyze) {
        w.menu=w.menu==5?0:5;
        w.typing=false;
        return;
    }
    if(w.menu!=5) return;
    const auto action=FitAction(h.index);
    if(action==FitAction::Close) {w.menu=0;return;}
    if(action==FitAction::Open) {s.request=A::WaveImport;return;}
    if(!ui.source.lengthMs()) return;
    if(action==FitAction::Band) {ui.band=(ui.band+1)%int(ui.source.levels.size());fitSelection(ui);return;}
    if(action==FitAction::All) {ui.first=0;ui.last=ui.source.lengthMs();fitSelection(ui);return;}
    if(action==FitAction::Reset) {fitSelection(ui);return;}
    const auto r=h.box;
    if(action==FitAction::Region && r.w>0) {
        const float ms=(s.mx-r.x)*ui.source.lengthMs()/r.w;
        ui.handle=std::abs(ms-ui.first)<std::abs(ms-ui.last)?0:1;
        ui.selecting=true;s.drag=h;
        fitMove(s,w,s.mx,s.my);
        return;
    }
    if(!ui.valid) return;
    if(action==FitAction::Graph && r.w>0 && r.h>0) {
        float nearest=1.e12f;
        int index=0;
        for(const auto& pt:ui.handles()) {
            const float dx=r.x+pt[0]*r.w/(ui.last-ui.first)-s.mx,dy=r.y+r.h*(1-pt[1])-s.my;
            if(dx*dx+dy*dy<nearest) {nearest=dx*dx+dy*dy;ui.handle=index;}
            ++index;
        }
        s.drag=h;
        return;
    }
    if((action==FitAction::Amp || action==FitAction::Mod) && !s.e.recording() && w.id==s.arcId) {
        auto* d=s.e.device(w.id);
        if(!d || d->type!="arc" || !s.p.findDevice(w.id)) return;
        const bool amp=action==FitAction::Amp;
        const S id=amp?"amp":"mod";
        const auto& f=ui.result;
        const char* keys[]={"A","D","S","R","ACurve","DCurve","RCurve"};
        const float values[]={f.attackMs,f.decayMs,f.sustain,f.releaseMs,f.attackCurve,f.decayCurve,f.releaseCurve};
        bool changed=false;
        for(int i=0;i<7;++i) {
            auto* p=d->find(id+keys[i]);
            if(!p || !std::isfinite(values[i])) return;
            if(std::abs(p->target.load()-values[i])>1.e-5f) changed=true;
        }
        if(changed) {
            s.checkpoint();
            for(int i=0;i<7;++i) {
                auto* p=d->find(id+keys[i]);
                s.e.setDeviceParam(w.id,id+keys[i],std::clamp(values[i],p->minV,p->maxV));
            }
            s.arcPreset=-1;
        }
        s.status=ui.message=amp?"Amplitude envelope applied":"Modulation envelope applied";
    }
}
