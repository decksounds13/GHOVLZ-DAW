#pragma once
#include "dsp/WaveData.h"
#include "dsp/WaveModifiers.h"
#include "ui/WaveSample.h"
#include "ui/EnvelopeFitUI.h"
#include "ui/Canvas.h"
#include <memory>
#include <string>
namespace ghovlz {
class Studio;
struct Target;
struct DeviceState;
enum class Action;
enum class WT {
    Open,Select,Factory,Wobble,Prev,Next,Key,Insert,Remove,Duplicate,Copy,Paste,ReverseKeys,
    Morph,Scope,Tool,Snap,View,Harmonics,Scroll,Brush,Shape,Process,Apply,Amount,
    Draw,Amplitude,Phase,Timeline,Stack,Formula,Generate,ImportMode,Period,Import,Export,Single,
    Undo,Redo,Clear,Render,Move,GridY,Zoom,Pan,Browse,Pick,ChooseFX,SetFX,Sweep,FadeEnd,Ghost,Expand,Shade,
    Modifiers,Modifier,Slice,SliceTool,Analyze,FitTool
};
struct WaveEdit {
    std::string id,message,formula="sin(tau*x+5*t*sin(tau*x*3))";
    bool typing=false,replace=false,drawn=false,dirty=true,copied=false,erase=false;
    int osc=0,table=-1,frame=0,tool=0,scope=0,morph=1,snap=0,harmonics=64,firstBin=1,
        effect=0,mode=0,period=2048,view=0,anchor=0,gridY=0,zoom=1,pan=0;
    float amount=.5f,brush=.025f,previousX=0,previousY=0,startX=0,startY=0;
    WaveSet custom;
    WaveTable blank;
    WaveFrame frameData{},before{},clipboard{};
    WaveSpectrum spectrum;
    std::array<WaveFrame,24> slices;
    bool stackDirty=true,sweep=false,ghost=true,expanded=true;
    int shade=1;
    Image layers,display;
    std::array<int,8> layerKey{};
    void ghostPlot(Canvas&,Rect,float live,const WaveFrame& scan);
    int menu=0,modifierIndex=0,modifierDrag=-1;
    bool modifierPicker=false;
    float modifierValue=0.f;
    WaveSample sample;
    EnvelopeFitUI fit;
    float endAmount=.85f,originalPosition=0;
    const WaveTable& data() const;
    void update();
    void select(int f);
};
WaveEdit& waveEdit(Studio&);
void wavePatchChanged(Studio&,bool history=false);
void wavePress(Studio&,const Target&,bool right,bool shift);
void waveMove(Studio&,float x,float y);
void waveRelease(Studio&);
bool waveFile(Studio&,Action,const std::string&);
void waveText(Studio&,const std::string&);
void waveWheel(Studio&,const Target&,int steps,bool shift);
} // namespace ghovlz
