#include "ui/Studio.h"
#include "io/WavFile.h"
#include "engine/StemSplit.h"
#include "dsp/Presets.h"
#include "dsp/Arc.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <chrono>

namespace ghovlz {
using A=Action;
namespace {
constexpr size_t maxFrames=125000000;
MixResult analyze(MixJob& job,const std::string& path,double beats,double bpm,float sensitivity,bool assisted) {
    MixResult out;
    auto fail=[&](std::string msg){out.error=std::move(msg);return std::move(out);};
    WavData wave;
    if(job.renderer) {
        auto& ghost=*job.renderer;
        wave.sampleRate=int(ghost.exportRate());
        const auto frames=std::round(beats*60/bpm*wave.sampleRate);
        if(!(frames>0 && frames<=maxFrames)) return fail("Check the length of the mix. The analysis limit is 125 million frames.");
        if(frames*2*3>500000000) return fail("Choose a shorter mix. Stereo project media is limited to 500 MB per WAV.");
        const int total=int(frames);
        wave.interleaved.resize(2*size_t(total));
        for(int pos=0;pos<total;) {
            if(job.cancel.load()) return {};
            int n=std::min(ghost.renderBlockSize(),total-pos);
            ghost.process(wave.interleaved.data()+2*pos,nullptr,n);
            pos+=n;
            job.progress=float(pos)/total;
        }
    } else {
        std::error_code ec;
        if(std::filesystem::file_size(std::filesystem::u8path(path),ec)>1000000000ull || ec)
            return fail("Check that the WAV is accessible and smaller than 1 GB.");
        if(!readWav(path,wave) || wave.interleaved.empty() || wave.channels<1 || wave.channels>2 ||
            wave.sampleRate<8000 || wave.sampleRate>192000 || wave.interleaved.size()/wave.channels>maxFrames)
            return fail("Choose a mono or stereo WAV, 8–192 kHz, up to 500 MB of PCM and 125 million frames.");
    }
    if(job.cancel.load()) return {};
    if(wave.interleaved.size()>500000000/3) return fail("Choose a shorter clip. Saved 24-bit media is limited to 500 MB per WAV.");
    float peak=0;
    for(float sample:wave.interleaved) {
        if(!std::isfinite(sample)) return fail("Non-finite audio detected. Check the source and plug-ins.");
        peak=std::max(peak,std::abs(sample));
    }
    if(peak<1e-6f) return fail("Silent source. Check your clip, track mutes and master level.");
    out.lengthQ=double(wave.interleaved.size()/wave.channels)/wave.sampleRate*bpm/60.;
    AnalysisAudio audio{wave.interleaved,wave.channels,wave.sampleRate,bpm,sensitivity,&job.cancel,&job.progress};
    auto media=[&](std::vector<float>& data){
        auto m=std::make_shared<Media>();
        m->sampleRate=wave.sampleRate;m->channels=wave.channels;
        m->interleaved=std::move(data);
        return m;
    };
    const auto stage=[&](int i){job.progress=0;job.stage=i;};
    PitchedParts lines;
    if(assisted) {
        stage(1);
        auto split=splitStems(audio);
        if(job.cancel.load()) return {};
        for(int j=0;j<3;++j) {
            auto& data=split.pcm[j];
            if(data.size()!=audio.pcm.size()) return fail("Unable to split this source. Try Direct.");
            auto& peaks=out.peaks[j];
            for(size_t k=0;k<peaks.size();++k) {
                if(job.cancel.load()) return {};
                for(size_t i=data.size()*k/peaks.size();i<data.size()*(k+1)/peaks.size();++i)
                    peaks[k]=std::max(peaks[k],std::abs(data[i]));
            }
            out.stems[j]=media(data);
        }
        stage(2);
        AnalysisAudio isolated=audio;
        isolated.pcm=out.stems[0]->interleaved;
        out.notes[0]=analyzeDrumStem(isolated,audio,halpernMap);
        if(job.cancel.load()) return {};
        // Recombine only the pitched stems to keep the detector's harmonic
        // rejection across the crossover, without feeding it the kick drum.
        stage(3);
        std::vector<float> tonal(audio.pcm.size());
        for(size_t i=0;i<tonal.size();++i) {
            if((i&65535)==0 && job.cancel.load()) return {};
            tonal[i]=out.stems[1]->interleaved[i]+out.stems[2]->interleaved[i];
        }
        isolated.pcm=tonal;
        lines=analyzePitches(isolated);
    } else {
        stage(2);
        out.notes[0]=analyzeDrums(audio,halpernMap);
        if(job.cancel.load()) return {};
        stage(3);
        lines=analyzePitches(audio);
    }
    out.original=media(wave.interleaved);
    out.notes[1]=std::move(lines.bass);
    out.notes[2]=std::move(lines.melody);
    for(auto& part:out.notes) {
        std::erase_if(part,[&](auto& n){return !(n.startQ>=0 && n.startQ<out.lengthQ && n.lengthQ>0);});
        for(auto& n:part) n.lengthQ=std::min(n.lengthQ,out.lengthQ-n.startQ);
        std::stable_sort(part.begin(),part.end(),[](const Note& a,const Note& b){return a.startQ<b.startQ;});
    }
    return out;
}
}
MixJob::~MixJob() {
    cancel=true;
    if(pending.valid()) pending.wait();
}
bool MixAnalysis::hasStems() const {
    return result.stems[0] && result.stems[1] && result.stems[2];
}
bool MixAnalysis::canAdd() const {
    if(!result.original || !result.error.empty()) return false;
    const bool midi=output!=1 && any();
    const bool audio=output!=0 && hasStems() && std::any_of(keepStem.begin(),keepStem.end(),[](bool on){return on;});
    return (midi || audio) && (!midi || validMap());
}
bool MixAnalysis::keepDrum(const Note& note) const {
    auto it=std::find(halpernMap.begin(),halpernMap.end(),note.pitch);
    if(it==halpernMap.end()) return false;
    const size_t drum=it-halpernMap.begin();
    return enabled[drum] && std::max(1,int(std::round(127*note.velocity)))>=minVelocity[drum];
}
bool MixAnalysis::any() const {
    if(include[0] && std::any_of(result.notes[0].begin(),result.notes[0].end(),
        [&](const Note& n){return keepDrum(n);})) return true;
    for(int i=1;i<3;++i) if(include[i] && !result.notes[i].empty()) return true;
    return false;
}
bool MixAnalysis::validMap() const {
    if(!include[0] || result.notes[0].empty()) return true;
    for(int i=0;i<8;++i) for(int j=0;j<i;++j)
        if(enabled[i] && enabled[j] && map[i]==map[j]) return false;
    return true;
}
std::vector<MidiPart> MixAnalysis::parts() const {
    std::vector<MidiPart> tracks;
    const char* names[]={"Drums","Bass MIDI","Melody MIDI"};
    for(int i=0;i<3;++i) if(include[i] && !result.notes[i].empty()) {
        MidiPart part{names[i],i==0?9:i-1,result.notes[i]};
        if(i==0) {
            std::erase_if(part.notes,[&](auto& n){return !keepDrum(n);});
            if(part.notes.empty()) continue;
            part.name=map==ggdMap?"Drums - M&M GGD":map==massiveGmMap?"Drums - M&M GM":map==halpernMap?"Drums - M&M Halpern":map==massive2Map?"Drums - M&M 2":map==gmMap?"Drums - GM":"Drums - Custom";
            for(auto& n:part.notes) {
                auto it=std::find(halpernMap.begin(),halpernMap.end(),n.pitch);
                if(it!=halpernMap.end()) n.pitch=map[it-halpernMap.begin()];
            }
        }
        tracks.push_back(std::move(part));
    }
    return tracks;
}
bool Studio::mixFile(A action,const std::string& path) {
    auto& m=analysis;
    if(!m.open || m.job || path.empty()) return false;
    if(action==A::MixFile) {
        m.filePath=path;
        auto name=std::filesystem::u8path(path).filename().u8string();
        m.fileName.assign(name.begin(),name.end());
        m.source=2;m.result={};m.message.clear();targets.clear();
        return true;
    }
    if(action==A::SaveStems && m.hasStems()) {
        namespace fs=std::filesystem;
        try {
            const auto root=fs::u8path(path);
            fs::path folder;
            for(int n=1;n<=999;++n) {
                auto dest=root/("GHOVLZ Stems "+std::to_string(n));
                if(fs::create_directory(dest)) {folder=dest;break;}
            }
            if(folder.empty()) {m.message="Select a different export folder.";return false;}
            const char* files[]={"01 Drums.wav","02 Bass.wav","03 Music.wav"};
            float peak=1.f;
            for(const auto& bins:m.result.peaks) peak=std::max(peak,*std::max_element(bins.begin(),bins.end()));
            // Preserve the level relationship if isolated stems exceed full scale.
            for(int n=0;n<3;++n) if(m.keepStem[n]) {
                auto file=(folder/files[n]).u8string();
                auto& stem=*m.result.stems[n];
                const float* data=stem.interleaved.data();
                std::vector<float> scaled;
                if(peak>1.f) {
                    scaled=stem.interleaved;
                    for(auto& v:scaled) v/=peak;
                    data=scaled.data();
                }
                if(!writeWav24(std::string(file.begin(),file.end()),data,stem.channels,
                               int(stem.interleaved.size()/stem.channels),stem.sampleRate)) {
                    m.message="Stem export incomplete. Check disk space.";return false;
                }
            }
            m.message="WAVs saved in "+folder.filename().string()+(peak>1?"   /   Lowered together to avoid clipping":"");
            return true;
        } catch(...) {m.message="Could not finish export. Check folder permissions and space.";return false;}
    }
    if(action!=A::MixSave || !m.any() || !m.validMap()) return false;
    std::string error;
    bool ok=writeMidiFile(path,m.bpm,m.parts(),error,m.result.lengthQ,p.numerator,p.denominator);
    if(ok) rememberMidi(path);
    m.message=ok?"Saved to Library > MIDI. You can still add the tracks here.":error;
    return ok;
}
void Studio::pollMix() {
    auto& m=analysis;
    if(!m.job || m.job->pending.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready) return;
    try {
        auto result=m.job->pending.get();
        if(m.job->cancel) m.message="Analysis cancelled";
        else {
            m.result=std::move(result);
            m.message=m.result.error;
            if(m.output==0 && m.message.empty() && std::all_of(m.result.notes.begin(),m.result.notes.end(),[](auto& v){return v.empty();}))
                m.message="No clear notes found. Try a more sensitive setting or a cleaner clip.";
        }
    } catch(...) {m.message="Analysis failed. Check the audio and available memory.";}
    m.job.reset();targets.clear();
}
void Studio::mixCommand(A a,int i,int delta) {
    auto& m=analysis;
    if(a==A::MixMidi && !m.open) {
        m.open=true;m.source=0;m.message.clear();m.result={};m.include.fill(true);m.enabled.fill(true);m.minVelocity.fill(0);
        m.output=i==1?1:0;m.assisted=true;m.keepStem.fill(true);
        nativeSearchFocus=pluginSearchFocus=midiLearn=false;
        targets.clear();return;
    }
    if(!m.open) return;
    if(a==A::MixClose) {
        if(m.job) m.job->cancel=true;
        else {m.open=false;m.result={};}
        targets.clear();return;
    }
    if(m.job) return;
    targets.clear();
    m.message.clear();
    if(a==A::MixSource && i>=0 && i<=1 && i!=m.source) {m.source=i;m.result={};}
    if(a==A::MixFile) request=A::MixFile;
    if(a==A::MixSensitivity && i>=0 && i<3 && m.sensitivity!=i) {m.sensitivity=i;m.result={};}
    if(a==A::MixOutput && i>=0 && i<=2) {
        m.output=i;
        if(i!=0 && !m.assisted) {m.assisted=true;m.result={};}
    }
    if(a==A::MixAssist && m.output==0 && m.assisted!=(i!=0)) {m.assisted=i!=0;m.result={};}
    if(a==A::MixStem && i>=0 && i<3) m.keepStem[i]=!m.keepStem[i];
    if(a==A::SaveStems && m.hasStems() && std::any_of(m.keepStem.begin(),m.keepStem.end(),[](bool v){return v;})) request=a;
    if(a==A::MixPart && i>=0 && i<3) m.include[i]=!m.include[i];
    if(a==A::MixMap && i>=0 && i<int(drumMaps.size())) m.map=drumMaps[i];
    if(a==A::MixVoice && i>=0 && i<8) m.enabled[i]=!m.enabled[i];
    if(a==A::MixMinVelocity && i>=0 && i<8) m.minVelocity[i]=std::clamp(delta,0,127);
    if(a==A::MixKey && i>=0 && i<8) m.map[i]=std::clamp(m.map[i]+delta,0,127);
    if(a==A::MixStart) {
        auto* only=m.source==1?selected():nullptr;
        if(m.source==1 && (!only || only->mediaId.empty())) {m.message="Select an audio clip in Arrange first.";return;}
        const double beats=only?only->lengthQ:end();
        if(m.source==0 && beats<=0) {m.message="Empty arrangement. Choose a WAV to analyze.";return;}
        if(m.source==2 && m.filePath.empty()) {request=A::MixFile;return;}
        if(!(p.bpm>0 && std::isfinite(p.bpm))) {m.message="Check project tempo.";return;}
        try {
            m.bpm=p.bpm;m.startQ=only?only->startQ:0;
            auto job=std::make_shared<MixJob>();
            if(m.source!=2) {
                job->renderer=e.analysisRenderer(only);
                if(!job->renderer) {m.message="Audio unavailable. Check the source.";return;}
            }
            m.result={};
            job->pending=std::async(std::launch::async,analyze,std::ref(*job),m.filePath,beats,m.bpm,.2f+.3f*m.sensitivity,m.assisted);
            m.job=std::move(job);
        } catch(...) {m.message="Could not start analysis. Check available memory.";}
    }
    if(a==A::MixRebuild) {beginRebuild();return;}
    if(a==A::MixSave && m.any() && m.validMap()) request=a;
    if(a==A::MixNew && m.canAdd()) {
        if(dirty) request=a;
        else addMixTracks(true);
    }
    if(a==A::MixInsert) addMixTracks(false);
}
void Studio::addMixTracks(bool fresh) {
    auto& m=analysis;
    if(!m.open || m.job || !m.canAdd() || e.recording()) return;
    if(p.bpm!=m.bpm) {m.result={};m.message="Tempo changed. Analyze again.";return;}
    auto parts=m.output==1?std::vector<MidiPart>{}:m.parts();
    const auto baseName=m.source==2?m.fileName:m.source==1 && selected()?selected()->name:p.name;
    const double start=fresh?0:m.startQ;
    const double duration=m.result.lengthQ;
    Project next=fresh?Project::makeEmpty():p;
    if(fresh) {
        next.bpm=p.bpm;next.numerator=p.numerator;next.denominator=p.denominator;
        next.metronome=false;next.name=baseName+" - "+(m.output==1?"Stems":"MIDI");
        next.loopEnd=duration;
    }
    std::vector<Track> generated;
    auto makeTrack=[&](std::string name,TrackType type,uint32_t color)->Track& {
        auto& t=generated.emplace_back();
        t.id=next.newId("track");t.type=type;t.name=std::move(name);t.output="master";t.color=color;
        auto& c=t.clips.emplace_back();
        c.id=next.newId("clip");c.startQ=start;c.lengthQ=duration;c.name=t.name;c.color=t.color;
        return t;
    };
    auto addAudio=[&](std::string name,const std::shared_ptr<Media>& media,bool mute,uint32_t color) {
        auto& t=makeTrack(std::move(name),TrackType::Audio,color);
        media->id=next.newId("media");
        next.media.emplace(media->id,media);
        t.mute=mute;
        t.clips[0].mediaId=media->id;
    };
    const bool reference=fresh || m.source==2;
    if(reference) addAudio("Source - "+baseName,m.result.original,true,0xff9096a8);
    for(auto& part:parts) {
        auto& t=makeTrack(part.name,TrackType::Midi,part.channel==9?0xffed9948:part.channel==0?0xff58c8ad:0xff8da8ef);
        t.volumeDb=part.channel==9?-4.f:-8.f;
        t.clips[0].notes=std::move(part.notes);
        auto& d=t.devices.emplace_back();
        d.id=next.newId("device");
        if(part.channel==9) {
            d.type="beatbox";d.name="Drum Machine";
            for(auto& kit:factoryPresets(d.type)) if(kit.name=="Steel Room") d.params=kit.params;
            // Assign enabled pads first. A disabled pad must never shadow
            // the same note as an enabled pad, including a custom mapping.
            std::array<bool,128> used{};
            for(int pass=0;pass<2;++pass) for(int pad=0;pad<8;++pad) {
                if(m.enabled[pad]!=(pass==0)) continue;
                int key=m.map[pad];
                while(used[key]) key=(key+1)%128;
                used[key]=true;d.params["note"+std::to_string(pad)]=float(key);
            }
        } else {
            auto& patch=arcPresets().at(part.channel==0?1:2);
            d.type="arc";d.name="ARC / "+patch.name;d.params=patch.params;
        }
    }
    if(m.output!=0 && m.hasStems()) {
        constexpr const char* names[]={"Drums stem","Bass stem","Music stem"};
        constexpr uint32_t colors[]={0xffed9948,0xff58c8ad,0xff8da8ef};
        for(int j=0;j<3;++j) if(m.keepStem[j]) addAudio(names[j],m.result.stems[j],!parts.empty(),colors[j]);
    }
    auto at=std::find_if(next.tracks.begin(),next.tracks.end(),[](const Track& t){return t.type==TrackType::Return;});
    const int index=int(at-next.tracks.begin())+(reference?1:0);
    next.tracks.insert(at,std::make_move_iterator(generated.begin()),std::make_move_iterator(generated.end()));
    if(!next.fixedLoop) next.loopEnd=std::max(next.loopEnd,start+duration);
    if(fresh) {
        reset(std::move(next));markEdited();panel=0;
    } else {
        checkpoint();p=std::move(next);refresh();
    }
    m.open=false;m.result={};
    select(index,0);navigate(View::Arrangement);fit();revealTrack=true;
    status=fresh?"Source muted   /   Press Space to play   /   Save As to keep this project":
        "Tracks added   /   Existing tracks unchanged   /   Ctrl+Z to undo";
}
}
