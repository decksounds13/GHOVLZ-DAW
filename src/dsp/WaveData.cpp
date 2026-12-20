#include "dsp/WaveData.h"
#include "dsp/Fft.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <string_view>

namespace ghovlz {
namespace {
constexpr int size=WaveFrame{}.size(), lastBin=size/2;
constexpr double pi=std::numbers::pi, tau=2*pi;
constexpr float silence=1.e-6f;
using Bins=std::vector<std::complex<float>>;

float sample(float v) {
    return std::isfinite(v)?std::clamp(v,-1.f,1.f):0.f;
}

void bound(WaveFrame& frame,bool normalize=false) {
    float peak=0;
    for(float& v:frame) {
        if(!std::isfinite(v)) v=0;
        peak=std::max(peak,std::abs(v));
    }
    // A single gain preserves harmonic ratios and avoids clipping new peaks.
    if(peak>1 || (normalize && peak>0)) for(float& v:frame) v/=peak;
}

Bins& scratch() {
    thread_local Bins bins(size);
    return bins;
}
Bins& forward(const WaveFrame& frame) {
    auto& bins=scratch();
    for(int i=0;i<size;++i) bins[i]={sample(frame[i]),0};
    fftRadix2(bins,false);
    return bins;
}
void inverse(Bins& bins,WaveFrame& frame) {
    for(int k=1;k<lastBin;++k) bins[size-k]=std::conj(bins[k]);
    fftRadix2(bins,true);
    for(int i=0;i<size;++i) frame[i]=bins[i].real();
    bound(frame);
}

float signedBin(const WaveSpectrum& spectrum,int k) {
    // DC and Nyquist are real only. Their phase is either zero or pi.
    const float amplitude=sample(spectrum.amplitude[k]);
    return std::isfinite(spectrum.phase[k]) && std::cos(spectrum.phase[k])<0?-amplitude:amplitude;
}

// A key can be edited in place. Compare its contents, never the address of a
// temporary selection. Keep one interval per worker during sweeps and export.
struct SpectrumCache {
    struct Key {
        WaveFrame source{};
        WaveSpectrum spectrum{};
        bool update(const WaveFrame& frame) {
            if(std::memcmp(source.data(),frame.data(),sizeof(float)*size)==0) return false;
            source=frame;
            spectrum=waveSpectrum(frame);
            return true;
        }
    } left,right;
    WaveFrame result{};
    float previous=-1;
    bool locked=false;
    WaveFrame morph(const WaveFrame& a,const WaveFrame& b,float t,bool lock) {
        const bool changedA=left.update(a);
        const bool changedB=right.update(b);
        if(!changedA && !changedB && t==previous && locked==lock) return result;
        previous=t;locked=lock;
        const auto& x=left.spectrum;
        const auto& y=right.spectrum;
        WaveSpectrum mixed{};
        for(int k=1;k<lastBin;++k) {
            const float l=x.amplitude[k],r=y.amplitude[k];
            if(l<silence && r<silence) continue;
            mixed.amplitude[k]=l+(r-l)*t;
            // A silent bin has no useful phase. Borrow the audible endpoint
            // so emerging or dying partials don't rotate unpredictably.
            const float start=l<silence?y.phase[k]:x.phase[k];
            const float end=r<silence?start:y.phase[k];
            const float delta=lock?0.f:std::remainder(end-start,float(tau));
            mixed.phase[k]=start+delta*t;
        }
        for(int k:{0,lastBin}) {
            const float v=std::lerp(signedBin(x,k),signedBin(y,k),t);
            mixed.amplitude[k]=std::abs(v);
            mixed.phase[k]=v<0?float(pi):0;
        }
        result=waveFromSpectrum(mixed);
        return result;
    }
};

double fold(double x) {return 1-std::abs(std::remainder(x-1,4.));}
double fraction(double x) {return x-std::floor(x);}

void smooth(WaveFrame& frame,int radius) {
    // Two circular moving averages yield a triangular smoothing kernel.
    for(int pass=0;pass<2;++pass) {
        const auto src=frame;
        double sum=0;
        for(int j=-radius;j<=radius;++j) sum+=src[(size+j)%size];
        for(int i=0;i<size;++i) {
            frame[i]=float(sum/(2*radius+1));
            sum+=double(src[(i+radius+1)%size])-src[(i+size-radius)%size];
        }
    }
}
} // namespace

WaveSpectrum waveSpectrum(const WaveFrame& frame) {
    auto& bins=forward(frame);
    WaveSpectrum out{};
    for(int k:{0,lastBin}) {
        const float value=bins[k].real()/size;
        out.amplitude[k]=std::abs(value);
        out.phase[k]=value<0?float(pi):0;
    }
    for(int k=1;k<lastBin;++k) {
        const float amplitude=std::abs(bins[k])*(2.f/size);
        if(amplitude<silence) continue;
        out.amplitude[k]=amplitude;
        // A unit sine has phase zero in the editor.
        out.phase[k]=std::atan2(bins[k].real(),-bins[k].imag());
    }
    return out;
}

WaveFrame waveFromSpectrum(const WaveSpectrum& spectrum) {
    auto& bins=scratch();
    for(int k:{0,lastBin}) bins[k]={signedBin(spectrum,k)*size,0};
    for(int k=1;k<lastBin;++k) {
        const float magnitude=spectrum.amplitude[k];
        if(!std::isfinite(magnitude) || magnitude<=0) {bins[k]={};continue;}
        const float phase=std::isfinite(spectrum.phase[k])?spectrum.phase[k]:0;
        const float scale=std::min(magnitude,2.f)*(size*.5f);
        bins[k]={scale*std::sin(phase),-scale*std::cos(phase)};
    }
    WaveFrame frame;
    inverse(bins,frame);
    return frame;
}

static WaveFrame sampleKeys(const std::map<int,WaveFrame>& keys,int morph,int frame) {
    if(keys.empty()) return {};
    frame=std::clamp(frame,0,255);
    auto next=keys.lower_bound(frame);
    if(next==keys.end() || next==keys.begin() || next->first==frame || morph==0) {
        if(next==keys.end() || (next!=keys.begin() && next->first!=frame)) --next;
        auto result=next->second;
        for(auto& v:result) v=sample(v);
        return result;
    }
    const auto prior=std::prev(next);
    const float t=float(double(frame)-prior->first)/float(double(next->first)-prior->first);
    if(morph==2 || morph==3) {
        thread_local SpectrumCache cache;
        return cache.morph(prior->second,next->second,t,morph==3);
    }
    WaveFrame result;
    for(int i=0;i<size;++i) result[i]=std::lerp(sample(prior->second[i]),sample(next->second[i]),t);
    return result;
}

WaveFrame sampleWaveFrame(const WaveTable& table,int frame) {
    return sampleKeys(table.keys,table.morph,frame);
}
WaveFrame sampleWaveSource(const WaveTable& table,int frame) {
    return sampleKeys(table.sourceKeys.empty()?table.keys:table.sourceKeys,table.morph,frame);
}
WaveFrame basicWave(int shape) {
    WaveFrame frame{};
    uint32_t state=0xda878945u;
    for(int i=0;i<size;++i) {
        const float x=float(i)/size;
        switch(shape) {
        case 1: frame[i]=1-4*std::abs(x-.5f);break;
        case 2: frame[i]=2*x-1;break;
        case 3: frame[i]=x<.5f?1.f:-1.f;break;
        case 4:
            state^=state<<13;state^=state>>17;state^=state<<5;
            frame[i]=float(state>>8)*(1.f/8388608)-1;
            break;
        default: frame[i]=float(std::sin(tau*x));break;
        }
    }
    return frame;
}

void processWaveFrame(WaveFrame& frame,WaveOp op,float amount) {
    using Op=WaveOp;
    amount=std::max(0.f,sample(amount));
    for(auto& v:frame) v=sample(v);
    switch(op) {
    case Op::Normalize: bound(frame,true);break;
    case Op::RemoveDC: {
        double mean=0;
        for(float v:frame) mean+=v;
        for(float& v:frame) v-=float(mean/size);
        bound(frame);
        break;
    }
    case Op::Align: {
        // Prefer the steepest rising crossing, then its nearest sample.
        int start=0;
        float steepest=0;
        for(int i=0;i<size;++i) {
            const int j=(i+1)%size;
            const float a=frame[i],b=frame[j];
            if(a<=0 && b>0 && b-a>steepest) {
                start=-a<b?i:j;
                steepest=b-a;
            }
        }
        std::rotate(frame.begin(),frame.begin()+start,frame.end());
        break;
    }
    case Op::Seam: {
        if(amount<=0) break;
        const int width=std::max(2,int(std::lround(amount*size*.25f)));
        const float join=(frame.front()+frame.back())*.5f;
        for(int i=0;i<width;++i) {
            const float mix=.5f+.5f*float(std::cos(pi*i/(width-1)));
            for(int j:{i,size-1-i}) frame[j]=std::lerp(frame[j],join,mix);
        }
        break;
    }
    case Op::Smooth:
        if(amount>0) smooth(frame,1+int(amount*amount*31));
        break;
    case Op::Invert: for(auto& v:frame) v=-v;break;
    case Op::Reverse: std::reverse(frame.begin(),frame.end());break;
    case Op::Fold:
        for(auto& v:frame) v=float(fold(v*(1+7*amount)));
        break;
    case Op::Lowpass: case Op::Highpass: case Op::Odd: case Op::Even: {
        const int cutoff=int(std::lround(std::exp2(10*amount)));
        auto& bins=forward(frame);
        for(int k=0;k<=lastBin;++k)
            if((op==Op::Lowpass && k>cutoff) || (op==Op::Highpass && k<cutoff) ||
               (op==Op::Odd && !(k%2)) || (op==Op::Even && (k==0 || k%2)))
                bins[k]={};
        inverse(bins,frame);
        break;
    }
    case Op::Crush: {
        if(amount<=0) break;
        const int bits=16-int(std::lround(15*amount));
        const float steps=float((1<<(bits-1))-1);
        for(auto& v:frame) {
            if(bits==1) v=v==0?0:std::copysign(1.f,v);
            else v=std::round(v*steps)/steps;
        }
        break;
    }
    case Op::Shift: {
        const int delay=int(std::lround(amount*size));
        std::rotate(frame.begin(),frame.end()-delay,frame.end());
        break;
    }
    case Op::Drive: {
        if(amount<=0) break;
        const float gain=1+amount*8,peak=std::tanh(gain);
        for(auto& v:frame) v=std::lerp(v,std::tanh(v*gain)/peak,amount);
        break;
    }
    case Op::Mirror:
        for(int i=0;i<size/2;++i) frame[size-1-i]=frame[i];
        break;
    case Op::Sync: {
        const auto src=frame;
        for(int i=0;i<size;++i) {
            const float pos=i*(1+7*amount);
            const int j=int(pos);
            frame[i]=std::lerp(src[j%size],src[(j+1)%size],pos-j);
        }
        break;
    }
    }
}

namespace {
// Compile once per expression. The evaluator's stack and running time have a
// fixed upper bound. There are no user functions, loops, or script bindings.
enum class Code {
    Number,X,T,Neg,Add,Sub,Mul,Div,Mod,Pow,Sin,Cos,Tan,Tanh,Asin,Acos,Atan,Atan2,Abs,
    Sqrt,Log,Exp,Sign,Floor,Ceil,Round,Fract,Min,Max,Clamp,Mix,Fold,Saw,Tri,Pulse
};
struct Function {std::string_view name;Code code;int count;};
constexpr Function functions[]{
    {"sin",Code::Sin,1},{"cos",Code::Cos,1},{"tan",Code::Tan,1},{"tanh",Code::Tanh,1},
    {"asin",Code::Asin,1},{"acos",Code::Acos,1},{"atan",Code::Atan,1},{"atan2",Code::Atan2,2},
    {"abs",Code::Abs,1},{"sqrt",Code::Sqrt,1},{"log",Code::Log,1},{"exp",Code::Exp,1},
    {"sign",Code::Sign,1},{"floor",Code::Floor,1},{"ceil",Code::Ceil,1},{"round",Code::Round,1},
    {"fract",Code::Fract,1},{"wrap",Code::Fract,1},{"min",Code::Min,2},{"max",Code::Max,2},
    {"pow",Code::Pow,2},{"mod",Code::Mod,2},{"clamp",Code::Clamp,3},{"mix",Code::Mix,3},
    {"fold",Code::Fold,1},{"saw",Code::Saw,1},{"tri",Code::Tri,1},{"pulse",Code::Pulse,2}
};
struct Instruction {Code code;int count;double value;};
struct Expression {
    static constexpr int limit=128;
    std::array<Instruction,limit> program{};
    int length=0;
    void emit(Code code,int count=0,double value=0) {
        if(length==limit) throw "Use at most 128 formula operations";
        program[length++]={code,count,value};
    }
    bool evaluate(double x,double t,float& out) const {
        std::array<double,limit> stack;
        int top=0;
        for(int i=0;i<length;++i) {
            const auto& op=program[i];
            if(top<op.count) return false;
            top-=op.count;
            const auto* p=stack.data()+top;
            double v=0;
            switch(op.code) {
            case Code::Number:v=op.value;break;
            case Code::X:v=x;break;
            case Code::T:v=t;break;
            case Code::Neg:v=-p[0];break;
            case Code::Add:v=p[0]+p[1];break;
            case Code::Sub:v=p[0]-p[1];break;
            case Code::Mul:v=p[0]*p[1];break;
            case Code::Div:if(p[1]==0) return false;v=p[0]/p[1];break;
            case Code::Mod:if(p[1]==0) return false;v=std::fmod(p[0],p[1]);break;
            case Code::Pow:v=std::pow(p[0],p[1]);break;
            case Code::Sin:v=std::sin(p[0]);break;
            case Code::Cos:v=std::cos(p[0]);break;
            case Code::Tan:v=std::tan(p[0]);break;
            case Code::Tanh:v=std::tanh(p[0]);break;
            case Code::Asin:v=std::asin(p[0]);break;
            case Code::Acos:v=std::acos(p[0]);break;
            case Code::Atan:v=std::atan(p[0]);break;
            case Code::Atan2:v=std::atan2(p[0],p[1]);break;
            case Code::Abs:v=std::abs(p[0]);break;
            case Code::Sqrt:v=std::sqrt(p[0]);break;
            case Code::Log:v=std::log(p[0]);break;
            case Code::Exp:v=std::exp(p[0]);break;
            case Code::Sign:v=(p[0]>0)-(p[0]<0);break;
            case Code::Floor:v=std::floor(p[0]);break;
            case Code::Ceil:v=std::ceil(p[0]);break;
            case Code::Round:v=std::round(p[0]);break;
            case Code::Fract:v=fraction(p[0]);break;
            case Code::Min:v=std::min(p[0],p[1]);break;
            case Code::Max:v=std::max(p[0],p[1]);break;
            case Code::Clamp:if(p[1]>p[2]) return false;v=std::clamp(p[0],p[1],p[2]);break;
            case Code::Mix:v=std::lerp(p[0],p[1],p[2]);break;
            case Code::Fold:v=fold(p[0]);break;
            case Code::Saw:v=2*fraction(p[0])-1;break;
            case Code::Tri:v=1-4*std::abs(fraction(p[0])-.5);break;
            case Code::Pulse:v=fraction(p[0])<p[1]?1:-1;break;
            }
            if(!std::isfinite(v) || std::abs(v)>1.e12) return false;
            stack[top++]=v;
        }
        if(top!=1) return false;
        out=float(stack[0]);
        return true;
    }
};

struct Parser {
    std::string_view text;
    size_t pos=0;
    Expression result;
    void skip() {
        while(pos<text.size() && (text[pos]==' ' || text[pos]=='\n' || text[pos]=='\r' || text[pos]=='\t')) ++pos;
    }
    bool take(char c) {
        skip();
        if(pos==text.size() || text[pos]!=c) return false;
        ++pos;return true;
    }
    void primary(int depth) {
        if(take('+')) {expression(3,depth+1);return;}
        if(take('-')) {expression(3,depth+1);result.emit(Code::Neg,1);return;}
        if(take('(')) {
            expression(1,depth+1);
            if(!take(')')) throw "Expected closing parenthesis";
            return;
        }
        if(pos==text.size()) throw "Expected a value";
        auto digit=[](char c){return c>='0' && c<='9';};
        if(text[pos]=='.' || digit(text[pos])) {
            double value=0;
            const auto parsed=std::from_chars(text.data()+pos,text.data()+text.size(),value);
            if(parsed.ec!=std::errc{}) throw "Invalid number";
            pos=size_t(parsed.ptr-text.data());
            result.emit(Code::Number,0,value);
            return;
        }
        const auto start=pos;
        while(pos<text.size() && ((text[pos]>='a' && text[pos]<='z') || digit(text[pos]))) ++pos;
        const auto word=text.substr(start,pos-start);
        if(word=="x") result.emit(Code::X);
        else if(word=="t") result.emit(Code::T);
        else if(word=="pi") result.emit(Code::Number,0,pi);
        else if(word=="tau") result.emit(Code::Number,0,tau);
        else if(word=="e") result.emit(Code::Number,0,std::numbers::e);
        else {
            for(const auto& fn:functions) if(fn.name==word) {
                if(!take('(')) throw "Expected opening parenthesis";
                for(int arg=0;arg<fn.count;++arg) {
                    if(arg && !take(',')) throw "Expected a comma and another value";
                    expression(1,depth+1);
                }
                if(!take(')')) throw "Expected closing parenthesis";
                result.emit(fn.code,fn.count);
                return;
            }
            throw "Unknown variable or function";
        }
    }
    void expression(int minimum,int depth) {
        if(depth>=24) throw "Formula nesting limit reached";
        primary(depth);
        for(;;) {
            skip();
            if(pos==text.size()) return;
            Code code;
            int power=1;
            switch(text[pos]) {
            case '+':code=Code::Add;break;
            case '-':code=Code::Sub;break;
            case '*':code=Code::Mul;power=2;break;
            case '/':code=Code::Div;power=2;break;
            case '%':code=Code::Mod;power=2;break;
            case '^':code=Code::Pow;power=3;break;
            default:return;
            }
            if(power<minimum) return;
            ++pos;
            expression(power+(code==Code::Pow?0:1),depth+1);
            result.emit(code,2);
        }
    }
};
} // namespace

bool waveFormula(const std::string& formula,float t,WaveFrame& result,std::string& error) {
    error.clear();
    if(formula.empty() || formula.size()>512) {error="Use a formula of 1 to 512 characters";return false;}
    if(!std::isfinite(t)) {error="Invalid frame position";return false;}
    Parser parser{formula};
    try {
        parser.expression(1,0);
        if(parser.pos!=formula.size()) throw "Unexpected character";
    } catch(const char* why) {
        error=std::string(why)+" near column "+std::to_string(parser.pos+1);
        return false;
    }
    WaveFrame candidate;
    const double position=std::clamp(double(t),0.,1.);
    for(int i=0;i<size;++i) {
        if(!parser.result.evaluate(double(i)/size,position,candidate[i])) {
            error="Invalid or excessive value at sample "+std::to_string(i+1);
            return false;
        }
    }
    bound(candidate);
    result=candidate;
    return true;
}
} // namespace ghovlz
