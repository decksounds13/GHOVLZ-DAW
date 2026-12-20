"""Offline Stratus articulation inference for GHOVLZ tab and PCM WAV input.
Python 3.10+, numpy. See STRATUS.md. Does not open Kontakt or modify the project.
"""
import argparse
import bisect
import json
from pathlib import Path
import wave
import numpy as np

DT = .005
LOW, HIGH = 85, 4800

def pcm(path):
    with wave.open(str(path), "rb") as w:
        sr, channels, width = w.getframerate(), w.getnchannels(), w.getsampwidth()
        if channels not in (1, 2) or width not in (2, 3, 4) or sr < 22050:
            raise ValueError("Use mono or stereo 16, 24 or 32-bit PCM WAV at 22.05 kHz or above.")
        data = w.readframes(w.getnframes())
    if width == 3:
        raw = np.frombuffer(data, "u1").reshape(-1, 3)
        x = raw[:,2].view("i1").astype("f") / 128
        x += raw[:,1].astype("f") / 32768
        x += raw[:,0].astype("f") / 8388608
    else:
        x = np.frombuffer(data,"<i%d"%width).astype("f") / float(1 << (8*width-1))
    x = x.reshape(-1,channels)
    step = max(1,int(sr/12000))
    # Decimate with a lowpass before measuring harmonics.
    i = np.arange(-12*step,12*step+1)
    h = np.sinc(i*.87/step)*np.hanning(len(i))
    h = np.asarray(h / h.sum(), dtype="f")
    return np.stack([np.convolve(a,h,"same")[::step] for a in x.T]), sr/step

def curves(audio, sr, side, pitches):
    # A separate harmonic template for each distinct grip avoids tracking the
    # entire distorted mix whenever a drum, bass or other guitar hits.
    width = round(.027*sr)*2
    size = 1 << int(np.ceil(np.log2(max(width, sr/12))))
    hz = np.fft.rfftfreq(size,1/sr)
    band = (hz>=LOW)&(hz<HIGH)
    freq = hz[band].astype("f")
    templates=[]
    for grip in pitches:
        target=np.zeros_like(freq)
        for n in grip:
            f=440*2**((n-69)/12)
            harmonics=np.maximum(1,np.rint(freq/f))
            bins=np.abs(freq-harmonics*f)
            w=np.exp(-.5*(bins/np.maximum(11,freq*.009))**2)
            target=np.maximum(target,w/harmonics**.28)
        templates.append(target/np.maximum(1.e-8,target.sum()))
    weights=np.asarray(templates,"f").T
    win=np.hanning(width).astype("f")
    times=np.rint(np.arange(0,audio.shape[1],sr*DT)).astype(int)
    frames=np.lib.stride_tricks.sliding_window_view(np.pad(audio,((0,0),(width//2,width//2))),width,axis=1)
    features=[]
    for start in range(0,len(times),384):
        sel=times[start:start+384]
        a=np.fft.rfft(frames[:,sel,:]*win,n=size,axis=-1)[:,:,band]
        own=a[side%len(a)]
        if len(a)==2:
            other=a[1-side]
            # Reduce coherent centred sources, then de-emphasize bins dominated
            # by the opposite side. The leakage floor keeps mono riffs audible.
            m=np.abs(own)
            power=np.abs(own-.62*other)**2*(.25+.75*m/(m+np.abs(other)+1e-8))
        else:
            power=np.abs(own)**2
        power=power.astype("f")
        lo=power[:,freq<650].mean(1)
        hi=power[:,freq>2000].mean(1)
        noise=power.mean(1)
        features.append(np.column_stack((power@weights,lo,hi,noise)))
    return 10*np.log10(np.maximum(np.vstack(features),1.e-10))

def describe(part, chart, audio, sr, side, bpm, offset):
    spq=60/bpm
    tuning=chart['tuning']
    events=part['events']
    sections=chart.get('sections') or [[0,"Song"]]
    if not events or len(tuning)>8: raise ValueError("Chart needs playable grips")
    grips=[]
    for item in events:
        q,length,frets=item[:3]
        if not (q>=0 and length>0 and len(tuning)==len(frets)):
            raise ValueError("Invalid timing or strings")
        notes=tuple(sorted(set(n+f for n,f in zip(tuning,frets) if f>=0)))
        if not notes or min(notes)<31 or max(notes)>100: raise ValueError("Check the guitar tuning")
        grips.append(notes)
    lookup={g:i for i,g in enumerate(sorted(set(grips)))}
    features=curves(audio,sr,side,lookup.keys())
    lows,highs,broad=features[:,-3:].T
    out=[]
    for i,e in enumerate(events):
        q,length,frets,chord=e[:4]
        mark=e[4] if len(e)>4 else ""
        start=(q-offset)*spq
        length*=spq
        gap=(events[i+1][0]-q)*spq if i+1<len(events) else length+.08
        if gap<=0: raise ValueError("Tab hits must be ordered and distinct")
        span=min(gap,max(.16,length*1.32+.045))
        peakpos=int(round(start/DT))
        a=max(0,peakpos)
        end=min(len(features),peakpos+round(span/DT))
        if a!=peakpos or end-a<9:
            raise ValueError("Check the source offset or short event at beat %.3f"%q)
        h=features[a:end,lookup[grips[i]]]
        h=np.convolve(np.pad(h,2,mode='edge'),np.array([1,2,3,2,1])/9,mode='valid')
        # Attack and body are local, rather than relative to song loudness.
        size=len(h)
        ear=min(18,max(5,int(size*.42)))
        peak=np.percentile(h[:ear],85)
        early=np.median(h[2:ear])
        tail=np.median(h[max(ear,int(size*.77)-2):size-1])
        fall=peak-tail
        body=np.median(h[ear:max(ear+1,int(.7*size))])
        slope=peak-body
        # A catch is a quick, sustained loss of harmonic energy. Keep a
        # gradual decay distinct from a sudden stop after a ringing note.
        pos=np.arange(6,size-4)
        before=h[np.maximum(0,pos-4)]
        after=h[np.minimum(size-1,pos+4)]
        delta=before-after
        local=np.minimum(peak-h[pos+3],delta) if len(pos) else []
        catch=0;drop=0.
        for j in np.argsort(local)[::-1]:
            t=int(pos[j])
            if delta[j]<5.8: break
            if peak-np.median(h[t+3:min(size,t+13)])>6.0 and np.median(h[t+2:])<peak-4.2:
                catch=t;drop=float(delta[j]);break
        banddiff=float(np.median(highs[a+3:a+ear]-lows[a+3:a+ear]))
        attack=float(np.percentile(highs[a:a+min(10,ear)],85))
        decay=float(attack-np.median(highs[a+ear:a+max(ear+1,int(.8*size))]))
        harmonic=float(np.median(h[2:ear]-broad[a+2:a+ear]))
        # Higher-frequency string noise can outlast a pitched note. Avoid
        # treating that noise as the next fretted pitch.
        t=catch if catch else min(size-2,int(.86*size))
        release=float(np.percentile(highs[a+max(0,t-3):a+min(size,t+6)],80)-np.median(highs[a+2:a+ear]))
        section=sections[max(0,bisect.bisect_right([r[0] for r in sections],q)-1)][1]
        out.append(dict(q=q,span=round(gap*1000),tab=round(length*1000),n=list(grips[i]),frets=frets,
                        chord=chord,mark=mark,section=section,level=peak,fall=fall,slope=slope,tilt=banddiff,
                        click=decay,harmonic=harmonic,release=release,drop=drop,cut=5*catch,
                        trace=[round(float(x),1) for x in np.interp(np.linspace(0,size-1,48),np.arange(size),h-peak)],
                        window=round(span*1000)))
    return out

def assign(parts,drums):
    """Heuristics, not calibrated probabilities. Separate attack type from note-off."""
    def collision(q):
        j=bisect.bisect_left(drums,q)
        return any(abs(t-q)<.034 for t in drums[max(0,j-1):j+1])
    for side,part in enumerate(parts):
        rows=part['hits']
        # Track-relative brightness and intensity survive source gain changes.
        lo,hi=np.percentile([r["level"] for r in rows],[12,92])
        median=float(np.median([r["tilt"] for r in rows]))
        for i,r in enumerate(rows):
            a=r['qsec']
            ending=a+r['cut']*.001
            drum=collision(a)
            simultaneous=any(j!=side and any(t['cut'] and abs(t['qsec']+.001*t['cut']-ending)<.032
                       for t in other['hits']) for j,other in enumerate(parts)) if r['cut'] else False
            weak=r['harmonic'] < -2.3 or r['level']<lo-2
            tight=r['span']<=330 and r['tab']<=.74*r['span']
            explicit=r['mark'].lower()
            # PM markings often start a passage. Only propagate across short,
            # similar notes close to the original string position and time.
            related=False
            for back in reversed(rows[max(0,i-7):i]):
                if back['section']!=r['section'] or back['mark'].lower() in ('ring','open','cut','>'):break
                if back['mark'].lower()=='pm':
                    related=(a-back['qsec']<=2.05 and tight and abs(back['n'][0]-r['n'][0])<=8)
                    break
            dark=r['tilt']<median-3.0
            fast=r['slope']>3.4 and r['fall']>4.8
            pick=r['click']>(10.5 if drum else 7.5)
            strongcut=bool(r['cut'] and (simultaneous or (r['drop']>7.4 and not weak and not collision(ending))))
            kind='Sustain'
            reason='ringing energy'
            if explicit in ('pm','mute','palm'):
                kind='Mute';reason='tab PM'
            elif explicit in ('choke','x','dead'):
                kind='Choke';reason='tab dead stroke'
            elif explicit in ('ring','open','oct','>','cut'):
                reason='tab '+explicit
            elif related and (dark or fast or pick):
                kind='Mute';reason='near PM and short'
            elif ((tight and dark and (fast or pick)) or
                  (fast and dark and pick and r['span']<355 and r['n'][0]<=57)) and not weak:
                kind='Mute';reason='dark fast decay'
            elif fast and not dark and not weak and r['span']<350 and r['fall']>8 and r['click']>6:
                kind='Staccato';reason='short bright decay'
            elif r['cut'] and r['slope']<3.5:
                reason='hold then lift'
            gate=r['tab']
            # Require actual evidence before moving releases. A pitch dropout
            # on a ringing lead buried under another guitar is not enough.
            lift='tab'
            if strongcut and (r['cut']>=.50*gate or simultaneous or kind=='Mute') and r['cut']<=1.45*gate:
                gate=r['cut']; lift='both sides' if simultaneous else 'energy drop'
            elif kind=='Mute':
                gate=min(gate,round(r['span']*(.49 if fast else .63)),165)
                lift='palm gate'
            elif kind=='Staccato':
                gate=min(gate,125);lift='short gate'
            elif explicit=='ring' and r['fall']<2.5:
                gate=min(gate+24,r['span']-8);lift='ring'
            elif kind=='Sustain' and r['slope']<2 and r['fall']<2 and r['tab']>.78*r['span']:
                gate=min(gate+12,r['span']-9);lift='ring'
            gate=int(np.clip(gate,20,r['span']-6))
            level=np.clip((r['level']-lo)/max(hi-lo,3),0,1)
            # Keep sustain below rake, staccato below snap. Mute velocity
            # controls damping so score it independently of playing level.
            vel=round(75+29*level+(9 if explicit=='>' else 0))
            if kind=='Mute':vel=round(63+21*level-8*dark-9*fast)
            if kind=='Staccato':vel=min(107,vel)
            ambiguous=bool(weak or (r['cut'] and lift=='tab' and abs(r['cut']-r['tab'])>45)
                           or (kind=='Mute' and explicit!='pm' and (drum or not fast))
                           or (kind=='Staccato') or (explicit=='cut' and not strongcut))
            if weak and r['click']>11 and r['fall']>7 and not drum and r['span']<340 and not explicit:
                reason='check for dead stroke'
                ambiguous=True
            r.update(type=kind,gate=gate,v=vel,why=reason,lift=lift,review=ambiguous,
                     both=simultaneous,drum=drum,weak=bool(weak))
            for key,val in r.items():
                if isinstance(val,(float,np.floating)): r[key]=round(float(val),6 if key in ('q','qsec') else 1)
                elif isinstance(val,np.bool_): r[key]=bool(val)

def analyze(chart,path,bpm,offset,drums):
    if not 20<=bpm<=400 or chart['format']!='GHOVLZ-TAB-1':raise ValueError("Check chart and BPM")
    if not 1<=len(chart['parts'])<=2: raise ValueError('Use a single part or a left/right pair')
    audio,sr=pcm(path)
    parts=[]
    for i,p in enumerate(chart['parts']):
        rows=describe(p,chart,audio,sr,i,bpm,offset)
        for row in rows:row['qsec']=(row['q']-offset)*60/bpm
        parts.append(dict(name=p['name'],hits=rows))
    assign(parts,sorted(drums))
    # Standard Stratus has its lowest playable E at MIDI 40. Raise only
    # the played notes, then tune the Kontakt instrument down by this amount.
    # D1 and D#1 directly below the low E are special gestures in the default map.
    low=min(min(h['n']) for part in parts for h in part['hits'])
    shift=max(0,40-low)
    return dict(noteShift=shift,title=chart['title'],parts=parts,bpm=bpm,sourceQ=offset,tuning=chart['tuning'],
                mapping=dict(Sustain=24,Mute=25,Staccato=28,Choke=30),lead=15)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tab",type=Path)
    parser.add_argument("out",type=Path)
    source=parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--project",type=Path,help="GHOVLZ project.json containing the reference clip")
    source.add_argument("--wav",type=Path)
    parser.add_argument("--track",type=int,default=1,help="Reference track number starting at 1")
    parser.add_argument("--drums",type=int,help="Optional numbered drum MIDI track for masking checks")
    parser.add_argument("--bpm",type=float)
    parser.add_argument("--offset",type=float,default=0,help="Project quarter where WAV frame 0 starts")
    args=parser.parse_args()
    drums=[]
    if args.project:
        p=json.loads(args.project.read_text(encoding="utf8"))
        clip=p["tracks"][args.track-1]["clips"][0]
        wav=args.project.parent/"audio"/(clip["media"]+".wav")
        offset=clip["start"]-clip.get("offset",0)
        bpm=p["bpm"]
        if args.drums:
            for c in p['tracks'][args.drums-1]['clips']:
                drums.extend((c['start']+n['start']-c.get('offset',0)-offset)*60/bpm for n in c['notes'] if n["vel"]>.5)
    else:
        if args.bpm is None: parser.error("--wav requires --bpm")
        bpm=args.bpm;offset=args.offset;wav=args.wav
    chart=json.loads(args.tab.read_text(encoding="utf8"))
    result=analyze(chart,wav,bpm,offset,drums)
    args.out.mkdir(parents=True,exist_ok=True)
    data=json.dumps(result,ensure_ascii=True,allow_nan=False,separators=(',',':'))
    (args.out/"Articulations.json").write_text(data,encoding='utf8')
    for part in result["parts"]:
        from collections import Counter
        rows=part['hits']
        print(part['name'],len(rows),Counter(r["type"] for r in rows),Counter(r["lift"] for r in rows),
              "review",sum(r["review"] for r in rows))
    page=Path(__file__).with_name('stratus_review.html')
    if page.exists():
        html=page.read_text(encoding="utf8").replace("/*PERFORMANCE_DATA*/null",data.replace('<','\\u003c'))
        (args.out/"Stratus review.html").write_text(html,encoding="utf8")

if __name__=="__main__":main()
