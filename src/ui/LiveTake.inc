    // Position the preview like the clip which will be committed on Stop.
    // The engine publishes one continuous source. Project its current pass
    // onto the loop with the same sample rounding used at commit.
    void liveTake(const Track& track,const Engine::TakePreview& view,Rect lane) {
        const bool midi=track.type==TrackType::Midi;
        if(!midi && (track.type!=TrackType::Audio || view.audio.empty())) return;
        const double origin=midi?view.startQ:view.audioStartQ;
        const double scale=lane.w/s.span;
        const double duration=midi?view.lengthQ:view.audioLengthQ;
        double current=origin,skip=0;
        int pass=1;
        const double sample=view.bucketQ/Engine::TakePreview::bucket;
        if(p.loop && !p.punchIn && !p.punchOut && p.loopEnd>p.loopStart && origin<p.loopEnd && sample>0) {
            const double first=std::max(1.,std::round((p.loopEnd-origin)/sample))*sample;
            const double cycle=std::max(1.,std::round((p.loopEnd-p.loopStart)/sample))*sample;
            if(duration>first+.5*sample && (duration-first)/cycle<2047) {
                const int complete=int(std::floor((duration-first-.5*sample)/cycle));
                pass=2+complete;
                current=p.loopStart;skip=first+complete*cycle;
            }
        }
        const double start=lane.x+(current-skip-s.left)*scale;
        const double finish=start+duration*scale;
        const float left=float(std::max(double(lane.x),start+skip*scale));
        const float right=float(std::min(double(lane.x+lane.w),finish));
        if(right<=left) return;
        float top=lane.y+2,width=right-left,h=lane.h-5;
        const auto ink=rgb(0xff9c9d);
        box({left,top,width,h},rgb(0x36161d).withAlpha(242),2);
        box({left,top,width,17},rgb(0x852e40),2);
        box({left,top,width,1},coral);
        if(width>=11) c.fillEllipse(left+7,top+9,2.7f,2.7f,coral);
        const char* channel=track.inputSource==InputSource::Left?"L":track.inputSource==InputSource::Right?"R":track.inputSource==InputSource::Sum?"Mono":"L+R";
        if(width>46) label(width<86?"REC":pass>1?"REC   Pass "+num(pass):midi?"REC   MIDI":"REC   Audio "+S(channel),
                           left+14,top+1,11,text,true,width-16);
        float height=h-21;
        if(midi) {
            int lowKey=127,highKey=0;
            for(auto& note:view.notes) {
                lowKey=std::min(lowKey,note.pitch);highKey=std::max(highKey,note.pitch);
            }
            const float step=height/std::max(12,highKey-lowKey+2);
            const float middle=top+19+height*.5f;
            for(auto& note:view.notes) {
                const float x0=float(std::max(double(left),start+note.start*scale));
                const float x1=float(std::min(double(right),start+note.end*scale));
                if(x1<=x0) continue;
                const auto y=middle-step*(note.pitch-.5f*(lowKey+highKey));
                const float size=std::clamp(step*.9f,1.5f,6.f);
                box({x0,y-size*.5f,std::max(1.f,x1-x0),size},
                    note.held?text:ink.withAlpha(uint8_t(105+note.velocity)),1);
            }
        } else {
            const int n=int(view.audio.size());
            const double pixels=view.bucketQ*scale;
            const int channels=track.inputSource==InputSource::Stereo?2:1;
            for(int ch=0;ch<channels;++ch) {
                const float middle=top+19+(ch+.5f)*height/channels;
                box({left,middle,width,1},coral.withAlpha(65));
                const bool useRight=inputChannel(track.inputSource,ch)!=0;
                for(int dx=0;dx<width;++dx) {
                    const int first=std::clamp(int((left+dx-start)/pixels),0,n-1);
                    const int last=std::clamp(int(std::ceil((left+dx+1-start)/pixels)),first+1,n);
                    float peak=0;
                    for(int k=first;k<last;++k)
                        peak=std::max(peak,track.inputSource==InputSource::Sum?view.audio[k].sum:
                                          useRight?view.audio[k].right:view.audio[k].left);
                    const float extent=std::min(1.f,peak)*height*.48f/channels;
                    if(extent>.2f) box({left+dx,middle-extent,1,2*extent},peak>=1?gold:ink);
                }
            }
        }
        if(finish<=lane.x+lane.w) box({right-1,top,2,h},coral);
    }
