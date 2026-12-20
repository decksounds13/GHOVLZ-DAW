#include "ui/Studio.h"
#include "ui/CopyLinks.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace ghovlz {
using A=Action;
namespace {
// Keep device curves with their clip. Match the same instance ordinal of the same
// device on the destination, leaving unmatched IDs dormant for the return trip.
int remapClipLanes(Clip& item,const Track& from,const Track& to) {
    int unmatched=0;
    const auto source="track:"+from.id+":";
    for(auto& lane:item.automation) {
        if(lane.id.starts_with(source)) {
            lane.id="track:"+to.id+":"+lane.id.substr(source.size());
            continue;
        }
        if(!lane.id.starts_with("device:")) continue;
        bool bound=false;
        for(const auto& d:from.devices) {
            const auto prefix="device:"+d.id+":";
            if(!lane.id.starts_with(prefix)) continue;
            auto same=[&](const DeviceState& other){
                return other.type==d.type && other.pluginPath==d.pluginPath;
            };
            int nth=0;
            for(const auto& x:from.devices) {
                if(&x==&d) break;
                if(same(x)) ++nth;
            }
            for(const auto& x:to.devices) if(same(x) && nth--==0) {
                lane.id="device:"+x.id+":"+lane.id.substr(prefix.size());
                bound=true;
                break;
            }
            break;
        }
        if(!bound && std::none_of(to.devices.begin(),to.devices.end(),[&](const auto& d){
            return lane.id.starts_with("device:"+d.id+":");
        })) ++unmatched;
    }
    return unmatched;
}
}
#include "ui/RangeEditing.inc"

void Studio::clipboardEdit(Action action,bool notes) {
    if(picking || e.recording() || (view!=View::Arrangement && view!=View::Piano)) return;
    if(automationFocus && automationOpen && !notes) {status="Select clips or notes first";return;}
    auto* c=selected();
    if(action!=A::Paste) {
        EditClipboard next;
        if(notes) {
            if(!c || !c->mediaId.empty()) return;
            double first=c->lengthQ;
            for(int index:noteSelection) {
                if(unsigned(index)>=c->notes.size()) return;
                auto n=c->notes[index];
                n.lengthQ=c->visibleLength(n);
                if(n.lengthQ<=0) continue;
                first=std::min(first,n.startQ);
                next.notes.push_back(n);
            }
            if(next.notes.empty()) {status="Select notes to copy";return;}
            for(auto& n:next.notes) n.startQ-=first;
        } else {
            auto source=clipSelection;
            expandLinked(source);
            if(source.empty()) {status="Select clips to copy";return;}
            double first=std::numeric_limits<double>::max();
            const int anchor=source.begin()->first;
            for(auto [r,j]:source) {
                const auto* t=track(r);
                if(!t || unsigned(j)>=t->clips.size()) return;
                first=std::min(first,t->clips[j].startQ);
                next.clips.push_back({r-anchor,t->clips[j],t->id});
            }
            for(auto& item:next.clips) item.clip.startQ-=first;
        }
        clipboard=std::move(next);
        const int count=int(clipboard.clips.size()+clipboard.notes.size());
        if(action==A::Cut) editSelection(A::Delete,notes);
        status=std::string(action==A::Cut?"Cut ":"Copied ")+std::to_string(count)+
               (notes?" notes":" clips")+"   /   Ctrl+V at playhead";
        return;
    }
    if(notes) {
        if(!c || !c->mediaId.empty() || clipboard.notes.empty()) {status="Copy notes in the piano roll first";return;}
        const double at=std::round((e.playhead()-c->startQ)/pianoStep())*pianoStep();
        double finish=at;
        for(const auto& n:clipboard.notes) finish=std::max(finish,at+n.startQ+n.lengthQ);
        if(at<0 || finish>c->lengthQ+1e-7) {status="Move the playhead inside the clip with room for the notes";return;}
        checkpoint();
        noteSelection.clear();
        for(auto n:clipboard.notes) {
            n.startQ+=at;
            noteSelection.insert(int(c->notes.size()));
            c->notes.push_back(n);
        }
        note=*noteSelection.begin();
        if(pianoSpan>0 && (at<pianoLeft || at>=pianoLeft+pianoSpan))
            pianoLeft=std::clamp(at,0.,std::max(0.,c->lengthQ-pianoSpan));
        if(!e.playing()) e.seek(c->startQ+finish);
        status="Pasted "+std::to_string(noteSelection.size())+" notes   /   Ctrl+Z to undo";
        refresh();
        return;
    }
    if(clipboard.clips.empty()) {status="Copy timeline clips first";return;}
    const double at=snap(e.playhead());
    double finish=at;
    int dormant=0;
    CopyLinks copies;
    auto items=clipboard.clips;
    for(auto& item:items) {
        auto* dest=track(row+item.offset);
        auto& copy=item.clip;
        if(!dest || row+item.offset<0 || row+item.offset>=int(p.tracks.size()) ||
           (copy.mediaId.empty()?!noteLane(*dest):dest->type!=TrackType::Audio)) {
            status="Select compatible destination tracks";return;
        }
        if(!copy.mediaId.empty() && !p.media.contains(copy.mediaId)) {
            status="Source audio is no longer in this project";return;
        }
        copy.startQ+=at;
        for(const auto& existing:dest->clips) if(existing.startQ<copy.startQ+copy.lengthQ-1e-7 &&
               copy.startQ<existing.startQ+existing.lengthQ-1e-7) {
            status="Paste needs an empty range   /   Move the playhead";return;
        }
        if(auto* from=p.findTrack(item.track);from && from!=dest) dormant+=remapClipLanes(copy,*from,*dest);
        finish=std::max(finish,copy.startQ+copy.lengthQ);
    }
    checkpoint();
    for(const auto& item:items) copies.reserveId(p,item.clip);
    std::set<ClipKey> added;
    for(auto& item:items) {
        copies.remap(item.clip);
        item.clip.passId.clear();
        auto& list=track(row+item.offset)->clips;
        added.emplace(row+item.offset,int(list.size()));
        list.push_back(std::move(item.clip));
    }
    select(added.begin()->first,added.begin()->second);
    clipSelection=std::move(added);
    syncCrossfades(true);
    if(!p.fixedLoop) p.loopEnd=std::max(p.loopEnd,finish);
    if(!e.playing()) e.seek(finish);
    if(at<left || at>=left+span) left=std::max(0.,at-step());
    revealTrack=true;
    refresh();
    status="Pasted "+std::to_string(items.size())+" clips   /   Ctrl+Z to undo";
    if(dormant) status+="   /   "+std::to_string(dormant)+" unmatched automation lanes";
}

void Studio::cancelArrangementDrag() {
    if(drag.action!=A::MoveClip && drag.action!=A::Lane) return;
    drag={}; preview={}; changed=copyDrag=ctrlClipClick=false;beforeClick.clear();
    collapseTo=-1;
}
void Studio::previewArrangement() {
    if(!preview.active || timeline.w<=0) return;
    auto& v=preview;
    if(drag.action==A::Lane) {
        const auto x=std::clamp(mx,timeline.x,timeline.x+timeline.w);
        const auto y=std::clamp(my,timeline.y,timeline.y+timeline.h);
        v.bounds={std::min(startX,x),std::min(startY,y),std::max(1.f,std::abs(x-startX)),std::max(1.f,std::abs(y-startY))};
        if(!v.add){
            auto region=gridRange(startX,x,drag.row);
            v.bounds.x=timeline.x+float((region.first-left)*timeline.w/span);
            v.bounds.w=std::max(1.f,float((region.end-region.first)*timeline.w/span));
            float top=timeline.y+timeline.h,bottom=timeline.y;
            for(auto& h:targets)if(h.action==A::Lane && h.row>=region.row1 && h.row<=region.row2){
                top=std::min(top,h.box.y);bottom=std::max(bottom,h.box.y+h.box.h);
            }
            if(top<bottom){v.bounds.y=top;v.bounds.h=bottom-top;}
        }
        v.marquee.clear();
        if(v.add) v.marquee=clipSelection;
        for(const auto& h:targets) {
            if(h.action!=A::MoveClip) continue;
            const auto& b=h.box;
            if(b.x<v.bounds.x+v.bounds.w && b.x+b.w>v.bounds.x &&
               b.y<v.bounds.y+v.bounds.h && b.y+b.h>v.bounds.y)
                v.marquee.emplace(h.row,h.index);
        }
        expandLinked(v.marquee);
        v.message=std::to_string(v.marquee.size())+" selected";
        return;
    }
    v.valid=false;
    v.message="Drop on a compatible track";
    int dest=-1;
    for(const auto& h:targets) if(h.action==A::Lane && h.box.contains(mx,my)) {
        dest=h.row; break;
    }
    if(dest<0 || dest>=int(p.tracks.size()) || clipSelection.empty()) return;
    v.destinations.clear();
    auto rows=arrangeRows(true);if(!automationOpen)rows.pop_back();
    const auto srcRow=std::find(rows.begin(),rows.end(),drag.row);
    const auto dstRow=std::find(rows.begin(),rows.end(),dest);
    if(srcRow==rows.end() || dstRow==rows.end()) return;
    v.rows=int(dstRow-srcRow);
    const auto delta=left-dragLeft+(mx-startX)*span/timeline.w;
    // Purely vertical moves must preserve off-grid performances.
    const double unit=altDown?0:step();
    if(std::abs(mx-startX)<3 && left==dragLeft) v.beats=0;
    else if(!unit) v.beats=delta;
    else if(drag.sub==1) v.beats=snap(original.startQ+delta)-original.startQ;
    else v.beats=std::round(delta/unit)*unit;
    for(auto [r,j]:clipSelection) {
        int target=r;
        if(v.rows) {
            const auto pos=std::find(rows.begin(),rows.end(),r);
            if(pos==rows.end()) {v.message="Unfold linked tracks before moving between rows";return;}
            const auto next=int(pos-rows.begin())+v.rows;
            if(next<0 || next>=int(rows.size())) return;
            target=rows[next];
        }
        v.destinations[r]=target;
        if(r<0 || r>=int(p.tracks.size()) || target<0 || target>=int(p.tracks.size()) ||
           j<0 || j>=int(track(r)->clips.size())) return;
        const auto& item=track(r)->clips[j];
        const auto& dst=*track(target);
        if(v.rows && (item.mediaId.empty()?!noteLane(dst):dst.type!=TrackType::Audio)) {
            v.message=item.mediaId.empty()?"MIDI needs a MIDI or ARC track":"Audio needs an audio track";
            return;
        }
        v.beats=std::max(v.beats,-item.startQ);
    }
    v.valid=true;
    v.message=std::string(v.copy?"Copy ":"Move ")+std::to_string(clipSelection.size())+"  /  "+track(dest)->name+
        (!unit?"   /   Free":drag.sub==1?"   /   Align start":"   /   Preserve offset");
}
Studio::TimeSelection Studio::gridRange(float a,float b,int lane) const {
    TimeSelection region;
    const double qp=span/std::max(1.f,timeline.w);
    auto point=[&](float x){return std::max(0.,left+(std::clamp(x,timeline.x,timeline.x+timeline.w)-timeline.x)*qp);};
    const double unit=altDown?0:step();
    const bool single=std::abs(a-b)<4;
    auto align=[&](double q){
        if(!unit)return q;
        const double near=std::round(q/unit)*unit;
        return std::abs(q-near)<=std::min(qp*6.,unit*.24)?near:q;
    };
    double l=align(point(std::min(a,b))),r=align(point(std::max(a,b)));
    if(unit){
        region.first=std::floor(l/unit+1e-8)*unit;
        region.end=single?region.first+unit:std::max(region.first+unit,std::ceil(r/unit-1e-8)*unit);
    }else{
        region.first=l;region.end=single?l:std::max(r,l+1./64.);
    }
    region.row1=region.row2=lane;
    if(drag.action==A::Lane){
        for(const auto& h:targets)if(h.action==A::Lane &&
            h.box.y<=std::max(startY,my)&&h.box.y+h.box.h>=std::min(startY,my)){
            region.row1=std::min(region.row1,h.row);region.row2=std::max(region.row2,h.row);
        }
    }
    return region;
}
void Studio::finishMarquee() {
    auto region=gridRange(startX,preview.active?mx:startX,drag.row);
    if(!preview.active) {
        if(!preview.add) {
            select(drag.row);
            timeSelection=region;
            playAnchor=region.first;e.seek(region.first);
            if(region.active())status="Time selected   /   Ctrl+L to loop   /   Right-click for punch";
        }
        return;
    }
    if(preview.marquee.empty()) select(drag.row);
    else {
        auto [r,j]=preview.marquee.contains({row,clip})?ClipKey{row,clip}:*preview.marquee.begin();
        select(r,j);
        clipSelection=std::move(preview.marquee);
    }
    if(!preview.add){timeSelection=region;timeDragged=true;playAnchor=region.first;}
    status=preview.message;
}
bool Studio::commitClipMove() {
    previewArrangement();
    if(!preview.valid) {status=preview.message;return false;}
    if(!preview.rows && std::abs(preview.beats)<1e-9) return false;
    checkpoint();
    int dormant=0;
    if(!preview.rows && !preview.copy) {
        for(auto [r,j]:clipSelection) {
            auto& clip=track(r)->clips[j];
            clip.startQ+=preview.beats;
            clip.takeId.clear();
        }
    } else {
        // Gather before erasing. One row may be both a source and a destination.
        const auto keys=clipSelection;
        CopyLinks copies;
        if(preview.copy) for(auto [r,j]:keys) copies.reserveId(p,track(r)->clips[j]);
        std::vector<Clip> moving;
        moving.reserve(keys.size());
        for(auto [r,j]:keys) {
            auto& item=moving.emplace_back(track(r)->clips[j]);
            item.startQ+=preview.beats;
            if(preview.copy) copies.remap(item);
            if(preview.rows) dormant+=remapClipLanes(item,*track(r),*track(preview.destinations.at(r)));
            // The slice becomes an independent arrangement clip if moved
            // away from its recorded time or copied to a new location.
            if(preview.rows || preview.beats!=0) item.takeId.clear();
        }
        if(!preview.copy) for(auto it=keys.rbegin();it!=keys.rend();++it) {
            auto& list=track(it->first)->clips;
            list.erase(list.begin()+it->second);
        }
        std::set<ClipKey> result;
        ClipKey primary{};
        auto src=moving.begin();
        for(auto [r,j]:keys) {
            const int dest=preview.destinations.at(r);
            auto& list=track(dest)->clips;
            ClipKey key{dest,int(list.size())};
            if(r==drag.row && j==drag.index) primary=key;
            result.insert(key);
            list.push_back(std::move(*src++));
        }
        select(primary.first,primary.second);
        clipSelection=std::move(result);
    }
    ClipKey anchor{row,clip};
    resolveDrops(clipSelection,anchor);
    row=anchor.first;clip=anchor.second;
    status=preview.message;
    if(dormant) status+="   /   "+std::to_string(dormant)+" unmatched device envelopes retained";
    return true;
}
} // namespace ghovlz
