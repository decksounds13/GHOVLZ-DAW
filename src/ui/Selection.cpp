#include "ui/Studio.h"
#include "ui/CopyLinks.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {
using A=Action;

void Studio::toggleClip(int r,int j) {
    const ClipKey key{r,j};
    std::set<ClipKey> cluster{key};
    expandLinked(cluster);
    if(clipSelection.contains(key)) {
        for(auto linked:cluster) clipSelection.erase(linked);
    } else clipSelection.insert(cluster.begin(),cluster.end());
    trackSelection.clear();headerAnchor.clear();
    note=-1;
    noteSelection.clear();
    if (clipSelection.empty()) clip=-1;
    else {
        const auto next=clipSelection.contains(key)?key:*clipSelection.rbegin();
        if (row!=next.first) rack=0;
        row=next.first;
        clip=next.second;
        centerNotes();
    }
}
void Studio::syncCrossfades(bool autoLink) {
    for(size_t i=0;i<p.tracks.size();++i) {
        auto& t=p.tracks[i];
        const Track* before=autoLink && !past.empty() && i<past.back().tracks.size() ?
            &past.back().tracks[i]:nullptr;
        t.syncCrossfades(before && before->id==t.id?before:nullptr);
    }
}
void Studio::applyCrossfade() {
    if(view!=View::Arrangement || clipSelection.size()!=2) {
        status="Shift-click two overlapping audio clips on the same track"; return;
    }
    const auto [r,a]=*clipSelection.begin();
    const auto [q,b]=*clipSelection.rbegin();
    if(r!=q) {status="Select two clips on one track";return;}
    auto& clips=track(r)->clips;
    const bool incoming=clips[a].linkIn.peer==clips[b].id;
    if(!clips[b].id.empty() && (incoming || clips[a].linkOut.peer==clips[b].id)) {
        checkpoint();
        track(r)->unlinkFade(clips[a],incoming);
        status="Crossfade removed";
        refresh();
        return;
    }
    auto earlier=clips[a],later=clips[b];
    if(!track(r)->linkCrossfade(earlier,later)) {
        status="Overlap two free audio edges without crossing another fade"; return;
    }
    checkpoint();
    clips[a]=std::move(earlier);
    clips[b]=std::move(later);
    status="Linked equal-power crossfade   /   X-fade again to remove";
    refresh();
}
void Studio::editSelection(Action action,bool notes) {
    auto* c=selected();
    if (notes) {
        if (!c || !c->mediaId.empty()) return;
        auto& list=c->notes;
        if (action==A::SelectAll) {
            noteSelection.clear();
            for (int i=0;i<int(list.size());++i)
                if(c->visibleLength(list[i])>0) noteSelection.insert(i);
            note=noteSelection.empty()?-1:*noteSelection.begin();
        } else if (!noteSelection.empty()) {
            if (action==A::Delete) {
                checkpoint();
                for(auto it=noteSelection.rbegin();it!=noteSelection.rend();++it) list.erase(list.begin()+*it);
                noteSelection.clear();
                note=-1;
            } else {
                double first=c->lengthQ,last=0;
                for(int i:noteSelection) {
                    first=std::min(first,list[i].startQ);
                    last=std::max(last,list[i].startQ+c->visibleLength(list[i]));
                }
                if (2*last-first>c->lengthQ+1e-6) {
                    status="Extend the clip to fit the copied notes";return;
                }
                checkpoint();
                auto source=noteSelection;
                noteSelection.clear();
                for(int i:source) {
                    auto next=list[i];next.startQ+=last-first;
                    list.push_back(next);
                    noteSelection.insert(int(list.size())-1);
                }
                note=*noteSelection.begin();
            }
            refresh(true);
        }
    } else if (view==View::Arrangement) {
        if (action==A::SelectAll) {
            clipSelection.clear();
            noteSelection.clear();
            note=-1;
            for(int i=0;i<int(p.tracks.size());++i) {
                auto& t=p.tracks[i];
                if (t.type==TrackType::Return) continue;
                for(int j=0;j<int(t.clips.size());++j) clipSelection.emplace(i,j);
            }
            if(!clipSelection.empty() && !clipSelection.contains({row,clip})) {
                row=clipSelection.begin()->first;clip=clipSelection.begin()->second;centerNotes();
            }
        } else if(!clipSelection.empty()) {
            expandLinked(clipSelection);
            checkpoint();
            if (action==A::Delete) {
                for(auto it=clipSelection.rbegin();it!=clipSelection.rend();++it) {
                    auto& list=track(it->first)->clips;
                    list.erase(list.begin()+it->second);
                }
                select(row);
            } else {
                const auto source=clipSelection;
                const ClipKey primary{row,clip};
                CopyLinks copies;
                double first=end(),last=0;
                for(auto [r,j]:source) {
                    const auto& item=track(r)->clips[j];
                    copies.reserveId(p,item);
                    first=std::min(first,item.startQ);
                    last=std::max(last,item.startQ+item.lengthQ);
                }
                clipSelection.clear();
                for(auto [r,j]:source) {
                    auto& list=track(r)->clips;
                    auto copy=list[j];copies.remap(copy);
                    copy.startQ+=last-first;
                    if (primary==ClipKey{r,j}) clip=int(list.size());
                    clipSelection.emplace(r,int(list.size()));
                    list.push_back(std::move(copy));
                }
                noteSelection.clear();note=-1;
                ClipKey anchor{row,clip};
                resolveDrops(clipSelection,anchor);
                row=anchor.first;clip=anchor.second;
                if(!p.fixedLoop) p.loopEnd=std::max(p.loopEnd,2*last-first);
                if(2*last-first>left+span) fit();
            }
            syncCrossfades(action==A::Duplicate);
            refresh(true);
        }
    }
}
void Studio::updatePianoViewport(const Clip& c) {
    if(pianoClip!=c.id || pianoSpan<=0 || pianoSpan>=c.lengthQ) {
        pianoClip=c.id;
        pianoSpan=c.lengthQ;
        pianoLeft=0;
    }
    pianoLeft=std::clamp(pianoLeft,0.,c.lengthQ-pianoSpan);
}
void Studio::zoomPiano(int direction,float anchor) {
    auto* c=selected();
    if(!c || !c->mediaId.empty() || keys.w<=0 || c->lengthQ<=0) return;
    updatePianoViewport(*c);
    const double rel=std::clamp(double(anchor-keys.x)/keys.w,0.,1.);
    const auto old=pianoSpan;
    pianoSpan=direction==0?c->lengthQ:std::clamp(old*(direction>0?.5:2.),std::min(1.,c->lengthQ),c->lengthQ);
    pianoLeft=std::clamp(pianoLeft+rel*(old-pianoSpan),0.,c->lengthQ-pianoSpan);
    status=direction==0?"Whole clip":"Ctrl + wheel to zoom   /   Shift + wheel to pan";
}
double Studio::pianoTime(float x) const {
    return pianoLeft+double(x-keys.x)*pianoSpan/std::max(1.f,keys.w);
}
int Studio::drumRow(int key) const {
    for(int i=0;i<8;++i) if(padNotes[i]==key) return 7-i;
    return -1;
}
Rect Studio::pianoRect(const Note& n,double length) const {
    const int j=drumRows?drumRow(n.pitch):high-n.pitch;
    if(j<0 || j>=pianoRows || n.startQ>=pianoLeft+pianoSpan || n.startQ+length<=pianoLeft ||
       length<=0 || pianoSpan<=0) return {};
    const float rh=keys.h/pianoRows;
    const float x=keys.x+float((n.startQ-pianoLeft)*keys.w/pianoSpan);
    const float start=std::max(keys.x,x);
    const float end=std::min(keys.x+keys.w,x+std::max(4.f,float(length*keys.w/pianoSpan)-1));
    return {start,keys.y+rh*j+1,std::max(0.f,end-start),rh-2};
}
void Studio::updateNoteMarquee() {
    auto* c=selected();
    if(!c || noteMarquee.draw || (!noteMarquee.active && std::abs(mx-startX)+std::abs(my-startY)<4)) return;
    noteMarquee.active=true;
    const float x=std::clamp(mx,keys.x,keys.x+keys.w), y=std::clamp(my,keys.y,keys.y+keys.h);
    auto& area=noteMarquee.box;
    area={std::min(startX,x),std::min(startY,y),std::abs(x-startX),std::abs(y-startY)};
    noteMarquee.notes.clear();
    if(noteMarquee.add) noteMarquee.notes=noteSelection;
    for(int i=0;i<int(c->notes.size());++i) {
        const auto& n=c->notes[i];
        const auto r=pianoRect(n,c->visibleLength(n));
        if(r.w>0 && r.x<=area.x+area.w && r.x+r.w>=area.x && r.y<=area.y+area.h && r.y+r.h>=area.y)
            noteMarquee.notes.insert(i);
    }
}
void Studio::cancelNoteMarquee() {
    if(drag.action==A::AddNote) drag={};
    noteMarquee={};
}
void Studio::finishNoteMarquee() {
    auto* c=selected();
    if(c && !c->mediaId.empty()) c=nullptr;
    if(c && noteMarquee.active) {
        noteSelection=std::move(noteMarquee.notes);
        note=noteSelection.empty()?-1:*noteSelection.begin();
        status=noteSelection.empty()?"Selection cleared":std::to_string(noteSelection.size())+
            " selected   /   Drag notes, ends or velocity together";
    } else if(c && !noteMarquee.add && !noteMarquee.draw) {
        note=-1;noteSelection.clear();
        if(!e.recording()){playAnchor=c->startQ+std::clamp(noteDelta(pianoTime(startX)),0.,c->lengthQ);e.seek(playAnchor);}
    } else if(c && !noteMarquee.add && c->lengthQ>0) {
        const auto pos=pianoTime(startX);
        const auto q=std::clamp(pianoSnap&&!altDown?std::floor(pos/pianoStep())*pianoStep():pos,0.,std::max(0.,c->lengthQ-.01));
        const double len=mx-startX>=4?std::max(.01,noteDelta(pianoTime(mx)-q)):noteLength;
        checkpoint();
        c->notes.push_back(Note{q,std::min(len,c->lengthQ-q),
            drumRows?padNotes[7-std::clamp(int((startY-keys.y)/keys.h*8),0,7)]:
            std::clamp(high-int((startY-keys.y)/keys.h*pianoRows),0,127),.8f});
        note=int(c->notes.size())-1;
        noteSelection={note};
        refresh();
    }
    cancelNoteMarquee();
}
void Studio::beginNoteDrag() {
    auto& list=selected()->notes;
    const auto source=noteSelection;
    noteSelection.clear();
    for(int i:source) {
        int target=i;
        const auto n=list[i];
        if(copyDrag) {target=int(list.size());list.push_back(n);}
        if (i==drag.index) note=target;
        noteSelection.insert(target);
        noteOrigins[target]=n;
    }
}
void Studio::moveNotes(float dx,float dy) {
    auto& c=*selected();
    double q=noteDelta(dx/keys.w*pianoSpan);
    int pitch=int(std::round(dy*pianoRows/keys.h));
    for(const auto& [index,n]:noteOrigins) {
        q=std::clamp(q,-n.startQ,std::max(0.,c.lengthQ-n.startQ-c.visibleLength(n)));
        if(drumRows) {
            const int j=drumRow(n.pitch);
            if(j<0) return;
            pitch=std::clamp(pitch,j-7,j);
        } else pitch=std::clamp(pitch,-n.pitch,127-n.pitch);
    }
    for(const auto& [index,n]:noteOrigins) {
        c.notes[index].startQ=n.startQ+q;
        c.notes[index].pitch=drumRows?padNotes[7-drumRow(n.pitch)+pitch]:n.pitch+pitch;
    }
}
} // namespace ghovlz
