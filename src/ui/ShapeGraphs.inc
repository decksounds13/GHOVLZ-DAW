// Included beside the other device graphs in EffectGraph.cpp.
void shapeGraph(Graph& g,const Targets& p) {
    const Device& d=p.device;
    const bool bypass=d.effectivelyBypassed();
    const float gain=bypass ? 0.f : shapeReading(d,0);
    const Color blue{101,197,238};
    if(d.type=="deesser") {
        const bool listen=p("listen")>=.5f, wide=p("mode")>=.5f;
        const float sr=std::max(8000.f,shapeReading(d,2));
        const float freq=std::min(p("freq"),sr*.46f);
        const float top=std::min(20000.f,.49f*sr);
        const float span=std::log(top/500.f);
        const float pos=std::log(freq/500.f)/span;
        const auto filter=Biquad::bandPass(sr,freq,p("q"));
        const float detector=bypass ? -160.f : shapeReading(d,1);
        const float range=1.f+p("mix")*(dbToGain(-p("range"))-1.f);
        const float current=dbToGain(gain);
        const auto value=[&](float t,float level,bool solo) {
            const float hzAtT=500.f*std::exp(t*span);
            const auto bp=response(filter,std::polar(1.,-double(tau*hzAtT/sr)));
            const auto output=solo ? bp : 1.0+(double(level)-1.)*(wide ? Complex(1.) : bp);
            return 1.f+db(float(std::abs(output)))/(solo ? 48.f : 24.f);
        };
        const S info=listen ? num(detector,1)+" dBFS" : num(std::max(0.f,-gain),1)+" dB GR";
        g.caption(listen?"LISTEN":wide?"WIDE":"SPLIT",hz(freq)+"    "+info,
                  "500 Hz",listen?"Detector":"Range / live",hz(top));
        // Reserve a detector meter and mark the threshold in dBFS.
        const float meter=g.x(1)-6;
        const float level=norm(1+detector/60.f), threshold=norm(1+p("threshold")/60.f);
        g.c.fillRect({meter,g.top,6,g.h},grid);
        if(level>0) g.c.fillRect({meter,g.y(level),6,g.h*level},blue);
        g.c.fillRect({meter-2,g.y(threshold),10,2},g.tint);
        g.w-=15;
        g.gridLines();
        if(!listen) g.plot([&](float t){return value(t,range,false);},blue,1);
        g.c.fillRect({g.x(pos),g.top,1,g.h},ref.withAlpha(130));
        g.plot([&](float t){return value(t,current,listen);},g.tint,listen ? 0 : 1);
        g.node(pos,value(pos,current,listen),g.tint);
        return;
    }
    // Time runs left to right. Dashed guides mark the wet attack and body
    // limits, with the actual linked gain trace after parallel mixing.
    const auto y=[](float dbValue){return .5f+dbValue/36.f;};
    const float mix=p("mix");
    const auto guide=[&](float dbValue) {
        return y(db(1+mix*(dbToGain(dbValue)-1)));
    };
    g.caption("GAIN",(gain>0?S("+"):S())+num(gain,1)+" dB","-640 ms","Attack / body","Now");
    g.gridLines();
    const float attack=guide(p("attack")), body=guide(p("body"));
    g.dry(attack,attack);
    g.dry(body,body);
    g.node(.03f,attack,g.tint);
    g.node(.03f,body,blue);
    const int cursor=int(shapeReading(d,3));
    float prev=g.y(.5f);
    for(int i=0;i<128;++i) {
        const float v=bypass ? 0.f : shapeReading(d,4+(cursor+i)%128);
        const float x=g.x(i/127.f), py=g.y(y(v));
        if(i) {
            const float left=g.x((i-1)/127.f);
            const Color color=std::abs(y(v)-attack)<=std::abs(y(v)-body) ? g.tint : blue;
            g.c.fillRect({left,std::min(py,g.y(.5f)),x-left,std::abs(py-g.y(.5f))},color.withAlpha(48));
            g.c.line(left,prev,x,py,color,1.8f);
        }
        prev=py;
    }
    g.node(1,y(gain),g.tint);
}
