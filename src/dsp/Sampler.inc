// Included in Devices.cpp. The factory banks share immutable PCM, loaded
// before the first Sampler enters the audio graph. Changing maps needs no I/O.
struct SampleZone {int root,begin,end;};
#include "dsp/GuitarMap.inc"
struct PickGroup {int low,high,soft,hard,offset;};
#include "dsp/DirectMap.inc"
constexpr auto directKeys=[]{
    std::array<std::array<int,2>,128> offsets{};
    for(auto& zone:directGroups)
        for(int key=zone.low;key<=zone.high;++key){
            if(zone.soft<=92) offsets[key][0]=zone.offset;
            if(zone.hard>=93) offsets[key][1]=zone.offset;
        }
    return offsets;
}();
struct GuitarBank {
    // The packer writes canonical little-endian mono PCM. Keep packed samples
    // in memory and interpolate directly without a second float copy.
    std::vector<int16_t> pcm;
    std::span<const SampleZone> zones;
    int rate;
    GuitarBank(const std::string& directory,const char* filename,std::span<const SampleZone> index,int sr=44100):zones(index),rate(sr){
        const auto path=directory+"/"+filename;
        int frames=0;
        WavData header;
        if(!readWavPrefix(path,header,0,frames) || header.channels!=1 || header.sampleRate!=rate ||
           frames!=index.back().end){zones={};return;}
        std::ifstream file(std::filesystem::u8path(path),std::ios::binary|std::ios::ate);
        if(!file || file.tellg()!=std::streampos(44+2*frames)){zones={};return;}
        file.seekg(44);
        pcm.resize(frames);
        if(!file.read(reinterpret_cast<char*>(pcm.data()),frames*2)){zones={};return;}
        if constexpr(std::endian::native==std::endian::big)
            for(auto& v:pcm) v=int16_t((uint16_t(v)>>8)|(uint16_t(v)<<8));
    }
    const SampleZone& nearest(int note) const {
        auto it=std::lower_bound(zones.begin(),zones.end(),note,
            [](const SampleZone& z,int key){return z.root<key;});
        if(it==zones.end() || (it!=zones.begin() && note-(it-1)->root<=it->root-note)) --it;
        return *it;
    }
};
struct GuitarBanks {
    GuitarBank bridge,nylon,direct;
    explicit GuitarBanks(const std::string& dir=assetDirectory()):
        bridge(dir,"Bridge-Clean.wav",bridgeZones),nylon(dir,"Spanish-Nylon.wav",nylonZones),
        direct(dir,"Bridge-DI.wav",directZones,48000){}
};
const GuitarBanks& guitarBanks(){
    static const GuitarBanks banks;
    return banks;
}
class Sampler final : public Device {
    struct Voice {
        const int16_t* packed=nullptr;
        const float* data=nullptr;
        bool active() const {return data || packed;}
        int length=0,key=0,channel=0,root=0;
        double pos=0,step=1,base=1;
        float amp=0,vel=0,elapsed=0,from=0;
        bool releasing=false;
        void release(){
            if(!releasing){releasing=true;from=amp;elapsed=0;}
        }
    };
    std::array<Voice,32> voices{};
    std::array<uint8_t,128> picks{};
    std::vector<float> sample;
    const GuitarBanks* banks=nullptr;
    std::shared_ptr<const GuitarBanks> local;
    bool custom=false;
    std::atomic<bool> panic{false};
    double rate=48000;
    void trigger(const MidiEvent& m,int map,double transpose) {
        Voice v;
        if(m.data1>127 || m.data2>127) return;
        v.key=m.data1;v.channel=m.status&15;v.vel=m.data2/127.f;
        if(map && banks) {
            const auto& b=map==3?banks->direct:map==1?banks->bridge:banks->nylon;
            if(b.zones.empty()) return;
            const auto& z=map==3?b.zones[directKeys[v.key][m.data2>=93]+(picks[v.key]++&3)]:b.nearest(v.key);
            v.root=z.root;
            v.packed=b.pcm.data()+z.begin;v.length=z.end-z.begin;
            v.base=b.rate/rate;
            v.vel*=.39f/32768.f;
        } else {
            if(sample.empty()) return;
            v.root=60;v.data=sample.data();v.length=int(sample.size());v.base=48000./rate;
        }
        v.base*=std::exp2((v.key-v.root)/12.);
        v.step=v.base*transpose;
        Voice* slot=nullptr;
        for(auto& playing:voices) {
            if(playing.active() && playing.key==v.key && playing.channel==v.channel) playing.release();
            if(!slot || !playing.active() || (slot->active() && (playing.releasing!=slot->releasing?
                playing.releasing:playing.amp*playing.vel<slot->amp*slot->vel))) slot=&playing;
        }
        *slot=v;
    }
public:
    size_t workingBytes() const override {return sizeof(*this)+controlBytes()+sample.capacity()*sizeof(float);}
    const std::vector<float>* customAudio() const {return custom?&sample:nullptr;}
    explicit Sampler(const std::string& directory={}) {
        if(!directory.empty()){
            // Samplers in this project share one bank, independent of other open projects.
            static std::mutex lock;
            static std::map<std::string,std::weak_ptr<const GuitarBanks>> cache;
            std::lock_guard guard(lock);
            std::erase_if(cache,[](const auto& entry){return entry.second.expired();});
            local=cache[directory].lock();
            if(!local){local=std::make_shared<GuitarBanks>(directory);cache[directory]=local;}
        }
        type="sampler";name="Sampler";
        params={P("root","Root",0,127,60),P("tune","Tune",-12,12,0),
                P("attack","Attack",.001f,1,.005f),P("release","Release",.01f,2,.2f),
                P("level","Level",0,1,.9f),
                P("attackCurve","Attack bend",-1,1,0),P("releaseCurve","Release bend",-1,1,0),
                P("map","Source",0,3,0)};
        params.back().choices={"Sample","Bridge","Nylon","Dry DI"};
        sample.resize(48000);
        for(int i=0;i<48000;++i)
            sample[i]=.4f*std::sin(2.f*kPi*220.f*i/48000.f)*std::exp(-3.f*i/48000.f);
    }
    void loadSample(const float* interleaved,int frames,int channels) override {
        if(!interleaved || frames<1 || channels<1) return;
        voices={};
        custom=true;
        sample.resize(frames);
        for(int i=0;i<frames;i++){
            float sum=0;
            for(int c=0;c<channels;c++) sum+=interleaved[size_t(i)*channels+c];
            sample[i]=sum/channels;
        }
        set("map",0);
    }
    void prepare(double sr,int) override {
        rate=sr;voices={};picks={};panic.store(false);
        banks=local?local.get():&guitarBanks();
    }
    void allNotesOff() override {panic.store(true);}
    void process(AudioBuffer& a,MidiBuffer& midi) override {
        if(panic.exchange(false)) voices={};
        if(a.channels<1 || effectivelyBypassed()){voices={};midi.clear();return;}
        const auto transpose=std::exp2((60.-at(0)-at(1))/12.);
        const float attack=1.f/std::max(1.f,float(rate)*at(2));
        const float release=1.f/std::max(1.f,float(rate)*at(3));
        const float level=at(4),ac=at(5),rc=at(6);
        const int map=std::clamp(int(std::round(at(7))),0,3);
        for(auto& v:voices) if(v.active()) v.step=v.base*transpose;
        // Merge live and sequenced events in timestamp order without allocating.
        auto& events=midi.events;
        for(size_t i=1;i<events.size();++i) {
            auto m=events[i];size_t j=i;
            while(j && m.sample<events[j-1].sample){events[j]=events[j-1];--j;}
            events[j]=m;
        }
        size_t next=0;
        for(int i=0;i<a.frames;i++) {
            while(next<events.size() && events[next].sample<=i) {
                auto& m=events[next++];
                if(m.isNoteOn()) trigger(m,map,transpose);
                else if(m.isNoteOff()) {
                    for(auto& v:voices) if(v.active() && v.key==m.data1 && v.channel==(m.status&15)) v.release();
                } else if((m.status&0xf0)==0xb0 && (m.data1==120 || m.data1==123)) {
                    for(auto& v:voices) if(v.channel==(m.status&15)){
                        if(m.data1==120) v={};else v.release();
                    }
                }
            }
            float sum=0;
            for(auto& v:voices) if(v.active()) {
                if(v.pos>=v.length-1){v={};continue;}
                v.elapsed=std::min(1.f,v.elapsed+(v.releasing?release:attack));
                v.amp=v.releasing?v.from*(1-automationShape(v.elapsed,rc)):automationShape(v.elapsed,ac);
                if(v.releasing && v.elapsed>=1){v={};continue;}
                const int frame=int(v.pos);
                const float f=float(v.pos-frame);
                const float x=v.packed?v.packed[frame]:v.data[frame];
                const float y=v.packed?v.packed[frame+1]:v.data[frame+1];
                sum+=v.amp*v.vel*(x+(y-x)*f);
                v.pos+=v.step;
            }
            a.ch(0)[i]+=sum*level;
            if(a.channels>1) a.ch(1)[i]+=sum*level;
        }
        midi.clear();
    }
};
