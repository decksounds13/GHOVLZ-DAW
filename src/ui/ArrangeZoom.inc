// Explicit framing commands keep a small, independent view history. Panning
// and wheel zoom remain continuous, so X can still undo an entire inspection.
void Studio::frameTimeline(Action action) {
    if(action==A::ZoomBack) {
        if(zoomHistory.empty()) {
            status="No earlier zoom   /   Focus a selection with Z or fit the song with W";
            return;
        }
        const auto [x,range]=zoomHistory.back();
        zoomHistory.pop_back();
        left=x;
        span=range;
    } else {
        const auto before=std::pair{left,span};
        if(action==A::Fit) fit();
        else {
            double start=-1,finish=0;
            if(timeSelection.active()){start=timeSelection.first;finish=timeSelection.end;}
            else for(auto [r,j]:clipSelection) {
                const auto* t=track(r);
                if(!t || j<0 || j>=int(t->clips.size())) continue;
                const auto& c=t->clips[j];
                if(c.lengthQ<=0) continue;
                start=start<0?c.startQ:std::min(start,c.startQ);
                finish=std::max(finish,c.startQ+c.lengthQ);
            }
            if(start<0) {
                if(!p.loop || p.loopEnd<=p.loopStart) {
                    status="Select clips or enable the loop to zoom in";
                    return;
                }
                start=p.loopStart;
                finish=p.loopEnd;
            }
            const double length=finish-start;
            // Keep enough space on each side to grab fade and trim handles.
            span=std::max(ArrangeGrid::minimumSpan,length*1.125);
            left=std::max(0.,start-(span-length)*.5);
        }
        if(left==before.first && span==before.second) return;
        if(zoomHistory.size()>=16) zoomHistory.pop_front();
        zoomHistory.push_back(before);
    }
    targets.clear();
}
