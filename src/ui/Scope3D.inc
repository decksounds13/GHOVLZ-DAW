    void scopeWaterfall(Rect r,ScopeAnalysis& data) {
        auto& scene=data.surface;
        auto& v=scene.parameters;
        auto& sc=s.scope;
        const float heights[]={.30f,.55f,.95f};
        const float depths[]={.67f,1,1.5f};
        v.height=heights[sc.values[M::Height]];v.depth=depths[sc.values[M::Depth]];
        v.style=float(sc.values[M::Style]);v.palette=float(sc.values[M::Palette]);
        v.ambient=float(sc.values[M::Lighting]);v.reverse=float(sc.values[M::Reverse]);
        v.closed=float(sc.values[M::Closed]);v.smooth=.45f*sc.values[M::Smooth];
        v.span=float(64+64*sc.values[M::Span]);v.exposure=.7f+.3f*sc.values[M::Exposure];
        scene.setup(r.w,r.h,sc.camera);
        if(c.drawSpectrum3D(scene,r)) return;
        // Portable canvas fallback projects the same Y-up height field as a wire mesh.
        c.clip(r);
        constexpr unsigned ramp[]={0x222c2c,0x343f43,0x464f59,0x5a5d6f,0x716e86,0x8d829c,0xab98b2,0xc9aec8};
        for(int i=0;i<int(v.span);i+=2) {
            int t=v.sy>0?int(v.span)-1-i:i;
            int row=(scene.cursor+Spectrum3D::rows-int(v.span)+t)%Spectrum3D::rows;
            float x=(2*t/(v.span-1)-1)*v.depth,x0=0,y0=0;
            for(int k=0;k<Spectrum3D::cols;++k) {
                float amp=scene.heights[row][k];
                float z=(1-2.f*k/(Spectrum3D::cols-1))*(v.reverse?-1:1);
                float y=(amp-.5f)*v.height;
                float d=3.36f+(v.sy*x-v.cy*z)*v.cp-y*v.sp;
                float u=r.x+.5f*r.w*(1+v.offsetX+v.sx*(v.cy*x+v.sy*z)/d);
                float p=r.y+.5f*r.h*(1-v.offsetY-v.syScale*(v.sp*(v.sy*x-v.cy*z)+v.cp*y)/d);
                if(k) c.line(x0,y0,u,p,scopeRamp(ramp,8,amp+.14f),1);
                x0=u;y0=p;
            }
        }
        c.resetClip();
    }

    void spectrumProbe(Rect r,const ScopeAnalysis& data) {
        const auto& scene=data.surface;
        const bool large=r.w>=400 && r.h>=165;
        if(large) {
            label("20 Hz - 20 kHz",r.x+9,r.y+8,12,low,true);
            const S time=s.scope.frozen?"HELD":"LIVE";
            label(time,r.x+r.w-46,r.y+8,12,s.scope.frozen?gold:mint,true);
        }
        if(r.w<235 || r.h<113) return;
        const auto hit=r.contains(meterX,meterY)?scene.pick((meterX-r.x)/r.w,(meterY-r.y)/r.h):Spectrum3D::Probe{};
        if(!hit) {
            if(large) label("Drag to orbit    /    Shift-drag to pan    /    Scroll to zoom",r.x+9,r.y+r.h-22,12,low);
            return;
        }
        const auto& slice=scene.readings[hit.row];
        const auto& value=slice[hit.band];
        auto peak=std::max_element(slice.begin(),slice.end(),[](auto a,auto b){return a.centiDb<b.centiDb;});
        auto hz=[&](auto cell){return scopeHz(float(cell.bin*data.rate/data.fftSize))+" Hz";};
        const S span=hit.age?num(hit.age*scene.hopSeconds,2)+" s ago":"Newest";
        const S main=value.bin?hz(value)+"    "+num(value.centiDb*.01,1)+" dBFS":"Below floor";
        const float width=std::min(r.w-12,large?284.f:219.f),height=large?80:48;
        const float x=meterX<r.x+r.w*.5f?r.x+r.w-6-width:r.x+6;
        const float y=meterY>r.y+r.h*.5f?r.y+6:r.y+r.h-height-6;
        box({x-1,y-1,width+2,height+2},edge,6);
        box({x,y,width,height},black.withAlpha(242),5);
        label(main,x+9,y+5,large?15:13,gold,true,width-16);
        label(span,x+9,y+25,12,low,true);
        if(peak->bin) label("Peak   "+hz(*peak),x+width-118,y+25,12,mint,true,114);
        if(large) {
            const float dx=(width-19)/(Spectrum3D::cols-1);
            for(int i=0;i<Spectrum3D::cols;++i) {
                float high=scene.heights[hit.row][i]*29.f;
                box({x+9+dx*i,y+72-high,dx,high},i==hit.band?gold:mint.withAlpha(150));
            }
            box({x+9+dx*hit.band,y+43,2,31},gold);
        }
        c.fillEllipse(meterX,meterY,5,5,black);
        c.fillEllipse(meterX,meterY,3.5f,3.5f,gold);
    }
    void cameraSettings(float x,float y) {
        auto& sc=s.scope;
        for(int i=M::Style;i<M::OptionCount;++i) {
            auto& spec=M::choices[i];
            const float top=y+135+(i-M::Style)*29;
            label(spec.label,x+409,top+5,14,low);
            btn({x+575,top,210,25},spec.values[sc.values[i]],A::ScopeOption,i,false,gold,{},-1,-1,13);
            label(">",x+764,top+4,13,muted,true);
        }
        label("CAMERA",x+409,y+404,12,mint,true);
        label(num(sc.camera.yaw)+" yaw    /    "+num(sc.camera.pitch)+" pitch    /    "+num(sc.camera.zoom,2)+"x",
              x+505,y+402,14,low);
        const char* commands[]={"Reset","-","+","Left","Right","Down","Up"};
        for(int i=0;i<7;++i) btn({x+408+i*54,y+428,49,28},commands[i],A::ScopeCamera,i,false,gold,{},-1,-1,13);
        label("Drag to orbit. Shift-drag to pan. Scroll to zoom.",x+409,y+467,14,text);
        label("Right-click the graph to reset the camera.",x+409,y+488,14,low);
    }
