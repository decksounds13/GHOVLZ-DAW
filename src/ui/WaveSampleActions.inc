// Included in WaveEdit.cpp after the shared commit helper.
bool sampleFile(Studio& s,WaveEdit& w,const std::filesystem::path& file) {
    if(w.sample.playing!=SliceOp::None) s.e.stopPreview();
    w.sample.playing=SliceOp::None;
    const bool ok=w.sample.load(file);
    w.message=ok?"Trim the source, then preview the table or fit the envelope.":w.sample.error;
    s.status=w.message;
    return ok;
}
void sampleMove(WaveEdit& w,int index,float u) {
    auto& a=w.sample;
    if(a.source.empty()) return;
    const int size=int(a.source.size());
    const auto op=SliceOp(index);
    const int at=a.viewStart+int(std::round(u*(a.viewEnd-a.viewStart)));
    if(op==SliceOp::Selection && a.dragging==SliceOp::Selection) {
        int length=a.last-a.first;
        const int begin=std::clamp(a.initial+at-a.anchor,0,size-length);
        a.trim(begin,begin+length);
    } else if(op==SliceOp::Start || (op==SliceOp::Selection && a.dragging==SliceOp::Start))
        a.trim(std::min(at,a.last-2),a.last);
    else if(op==SliceOp::End || (op==SliceOp::Selection && a.dragging==SliceOp::End))
        a.trim(a.first,at);
    else if(op==SliceOp::Window) {
        a.window=std::clamp(int(std::round(2*std::pow(.5*a.limit(),u))),2,a.limit());a.dirty=true;
    } else if(op==SliceOp::Count) {
        a.count=1+int(std::round(u*255));a.dirty=true;
    } else if(op==SliceOp::Scan) a.cursor=int(std::round(u*255));
}
void sampleRelease(WaveEdit& w) {
    auto& a=w.sample;
    a.dragging=SliceOp::None;
    if(a.dirty) a.rebuild();
}
void sampleWheel(WaveEdit& w,int index,int dir,bool shift) {
    auto& a=w.sample;
    if(a.source.empty()) return;
    const int stepSize=dir*(shift?64:1);
    switch(SliceOp(index)) {
        case SliceOp::Start:a.trim(std::min(a.last-2,a.first+stepSize),a.last);break;
        case SliceOp::End:a.trim(a.first,a.last+stepSize);break;
        case SliceOp::Window:a.window=std::clamp(a.window+stepSize,2,a.limit());break;
        case SliceOp::Count:a.count=std::clamp(a.count+dir*(shift?16:1),1,256);break;
        case SliceOp::Scan:a.cursor=std::clamp(a.cursor+dir*(shift?16:1),0,255);return;
        case SliceOp::Selection:a.zoom(dir);return;
        default:return;
    }
    a.rebuild();
}
void samplePress(Studio& s,WaveEdit& w,const Target& h,bool right,bool shift) {
    using Op=SliceOp;
    auto& a=w.sample;
    const auto op=Op(h.index);
    w.menu=4;
    if(op==Op::None) return;
    bool stop=a.playing==op && s.e.previewProgress()>=0;
    if(a.playing!=Op::None) s.e.stopPreview();
    a.playing=Op::None;
    if(op==Op::Close) {w.menu=0;return;}
    if(op==Op::Open) {s.request=A::WaveImport;return;}
    if(a.source.empty()) return;
    switch(op) {
        case Op::Source:case Op::Listen: {
            if(stop) return;
            if(!s.outputAvailable) {w.message="Audio is offline";return;}
            auto audio=a.preview(op==Op::Listen,int(s.e.exportRate()));
            if(!audio) {w.message=a.error.empty()?"Cannot audition this selection":a.error;return;}
            s.stopLibraryAudition();
            s.sound.stopListen();
            if(s.e.playPreview(std::move(audio))) a.playing=op;
            else w.message="Preview unavailable";
            return;
        }
        case Op::Fit:sampleToFit(s,w,a.path,1000.*a.first/a.rate,1000.*a.last/a.rate);return;
        case Op::Commit: {
            if(a.dirty || a.candidate.keys.empty()) {w.message="Adjust the selection first";return;}
            bool ok=false;
            if(a.mode==SliceMode::Single) {
                const auto& current=w.data();
                if(!current.modifiers.empty() && !current.editSource) {
                    w.menu=3;w.message="Choose Edit source or Flatten in Modifiers first";return;
                }
                auto next=current;
                next.keys[w.frame]=a.candidate.keys.begin()->second;
                ok=commit(s,w,std::move(next));
            } else ok=commit(s,w,a.candidate,a.cursor);
            if(ok) w.menu=0;
            return;
        }
        case Op::ResetZoom:a.fit(false);return;
        case Op::Zoom:a.fit(true);return;
        case Op::Whole:a.fit(false);a.trim(0,int(a.source.size()));break;
        case Op::Pitch:a.mode=SliceMode::Pitch;break;
        case Op::Fixed:a.mode=SliceMode::Fixed;break;
        case Op::Sliding:a.mode=SliceMode::Sliding;break;
        case Op::Single:a.mode=SliceMode::Single;break;
        case Op::Align:a.align=!a.align;break;
        case Op::Normalize:a.normalize=!a.normalize;break;
        case Op::Seam:a.seam=!a.seam;break;
        case Op::Start:case Op::End:case Op::Selection:case Op::Count:case Op::Window:case Op::Scan: {
            if(right && op==Op::Selection) {a.fit(false);a.trim(0,int(a.source.size()));break;}
            const float u=clamp01((s.mx-h.box.x)/std::max(1.f,h.box.w));
            a.dragging=op;
            if(op==Op::Selection) {
                a.anchor=a.viewStart+int(std::round(u*(a.viewEnd-a.viewStart)));
                a.initial=a.first;
                if(!shift) a.dragging=a.anchor<(a.first+a.last)/2?Op::Start:Op::End;
            }
            s.drag=h;
            sampleMove(w,h.index,u);return;
        }
        default:return;
    }
    a.rebuild();
}
