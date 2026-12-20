// Included inside the EffectGraph.cpp helpers.
void stereoGraph(Graph& g,const Targets& p) {
    auto read=[&](int index){return stereoReading(p.device,index);};
    const Color aqua{99,205,239}, positive{102,211,168}, danger{249,117,121};
    if (p.device.type=="autopan") {
        const int wave=int(std::round(p("wave")));
        const float depth=p("depth"),phase=p("phase")/360,offset=p("offset")/360,shape=p("shape");
        const float speed=p("rate"),cursor=norm(read(0));
        const bool together=phase==0 || phase==1;
        g.caption(together?"TREMOLO":"AUTO PAN",num(speed,2)+" Hz","L",
                  together?"In phase":num(phase*360)+" deg","R");
        g.gridLines();
        auto curve=[&](float t) {
            t-=std::floor(t);
            float v=wave==0?std::sin(tau*t):wave==1?1-4*std::abs(t-.5f):
                    wave==2?2*t-1:t<.5f-.42f*shape?1.f:-1.f;
            v*=(1+6*shape)/(1+6*shape*std::abs(v));
            return std::sqrt(std::max(0.f,.5f-.5f*depth*v));
        };
        // Shade the separation once. Overlapping translucent fills can
        // obscure the channels and create stripes in the software renderer.
        const float unity=.70710678f;
        for (int i=0;i<int(g.w);++i) {
            const float t=(i+.5f)/g.w+offset;
            const float left=curve(t),right=together?unity:curve(t+phase);
            const float y0=g.y(left),y1=g.y(right);
            const Color color=together || left>right?g.tint:aqua;
            if (std::abs(y0-y1)>1)
                g.c.fillRect({std::round(g.left)+i,std::min(y0,y1),1,std::abs(y0-y1)},color.withAlpha(42));
        }
        g.c.fillRect({g.left,g.y(unity),g.w,1},axis);
        g.plot([&](float t){return curve(t+offset);},g.tint,-1);
        if (!together) g.plot([&](float t){return curve(t+offset+phase);},aqua,-1);
        g.c.fillRect({g.x(cursor)-.5f,g.top,1,g.h},ink.withAlpha(175));
        g.node(cursor,read(1)*.70710678f,g.tint);
        if (!together) g.node(cursor,read(2)*.70710678f,aqua);
        g.c.fillRect({g.left,g.y(0)+2,12,2},g.tint);
        g.c.fillRect({g.x(1)-12,g.y(0)+2,12,2},together?g.tint:aqua);
        return;
    }

    const float corr=std::clamp(read(0),-1.f,1.f),mid=read(1),side=read(2);
    const bool active=mid+side>1.e-5f;
    const S value=active?S(corr>0?"+":"")+num(corr,2):"--";
    const S band=p("bass")>=1?"Mono "+hz(p("bass")):num(p("width")*100)+"% width";
    g.caption("STEREO","Corr "+value,"-1",band,"+1");
    const float bar=std::min(9.f,g.h*.45f),bottom=g.y(0);
    const float above=g.h-bar-6;
    if (above>=22) {
        // Vectorscope. The vertical axis is mono, horizontal is anti-phase.
        // RMS normalisation keeps quieter takes legible during gain staging.
        const float radius=std::min(above*.49f,g.w*.23f);
        const float x=g.x(.24f),y=g.top+above*.5f;
        g.c.fillEllipse(x,y,radius,radius,axis);
        g.c.fillEllipse(x,y,radius-1,radius-1,panel);
        const float diagonal=.7071f*radius;
        for (float sign:{-1.f,1.f}) {
            g.c.line(x-diagonal,y-sign*diagonal,x+diagonal,y+sign*diagonal,grid,1);
            g.c.line(x+sign*radius,y,x,y,axis,1);
            g.c.line(x,y+sign*radius,x,y,axis,1);
        }
        if (active) {
            const float range=std::max(.001f,2.05f*std::hypot(mid,side));
            for (int i=0;i<96;++i) {
                const float sx=read(4+i*2),my=read(5+i*2);
                const float scale=(radius-1)/std::max(range,std::hypot(sx,my));
                g.c.fillEllipse(x+sx*scale,y-my*scale,1.2f,1.2f,
                                (std::abs(sx)>std::abs(my)?danger:aqua).withAlpha(176));
            }
        }
        const float start=g.x(.49f)+14,width=g.x(1)-start;
        const float h=std::min(8.f,above*.22f);
        for (int i=0;i<2;++i) {
            const float cy=g.top+above*(i?.75f:.25f);
            const float level=norm((db(i?side:mid)+48)/54);
            const Color tint=i?aqua:g.tint;
            g.c.drawText(i?"S":"M",start-15,cy-7,12,tint,true);
            g.c.fillRect({start,cy-h*.5f,width,h},grid);
            if (level>0) g.c.fillRect({start,cy-h*.5f,width*level,h},tint.withAlpha(213));
            g.c.fillRect({start+width*48/54,cy-h*.5f-1,1,h+2},ink);
        }
    }
    const float top=bottom-bar;
    g.c.fillRect({g.left,top,g.w*.5f,bar},danger.withAlpha(58));
    g.c.fillRect({g.x(.5f),top,g.w*.5f,bar},positive.withAlpha(58));
    if (active) {
        const float x=g.x(.5f+.5f*corr);
        const Color tint=corr<0?danger:positive;
        g.c.fillRect({std::min(g.x(.5f),x),top,std::abs(corr)*g.w*.5f,bar},tint.withAlpha(165));
        g.c.fillRect({x-1.5f,top-2,3,bar+4},tint);
    }
    g.c.fillRect({g.x(.5f)-.5f,top-2,1,bar+4},ink);
}
