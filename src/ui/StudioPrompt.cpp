#include "ui/StudioPrompt.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace ghovlz {
int StudioPrompt::hit(float x,float y) const {
    if(closeBox.contains(x,y))return 2;
    if(!notice() && cancelBox.contains(x,y))return 0;
    if(acceptBox.contains(x,y))return 1;
    return -1;
}
namespace {
// Break at a word or path separator when possible. Long filenames must
// remain accessible and never split a UTF-8 character.
std::vector<std::string> lines(Canvas& c,const std::string& text,float width) {
    std::vector<std::string> out;
    for(size_t first=0;first<text.size();){
        auto end=text.find('\n',first);
        if(end==std::string::npos)end=text.size();
        if(first==end){out.emplace_back();++first;continue;}
        while(first<end) {
            size_t n=first,good=first,cut=first;
            while(n<end){
                ++n;while(n<end && (text[n]&0xc0)==0x80)++n;
                if(c.textWidth(text.substr(first,n-first),15,false)>width && good>first)break;
                good=n;
                if(text[n-1]==' '||text[n-1]=='/'||text[n-1]=='\\')cut=n;
            }
            if(good<end && cut>first)good=cut;
            out.push_back(text.substr(first,good-first));first=good;
            while(first<end && text[first]==' ')++first;
        }
        first=end+1;
    }
    return out;
}
}
void StudioPrompt::paint(Canvas& c,bool opening){
    const float w=float(c.width()),h=float(c.height());
    const Color paper{242,244,248},low{179,186,198},muted{140,150,166},ink{19,21,26};
    const bool warning=kind==Kind::Discard || kind==Kind::Error;
    const Color accent=warning?Color{255,124,110}:kind==Kind::Result?Color{108,220,178}:Color{255,181,90};
    const float width=std::min(534.f,w-38);
    const float inset=26,inner=width-2*inset;
    const auto words=lines(c,message,inner-14);
    const float contextH=context.empty()?0:43;
    const float top=98+contextH;
    const int count=std::clamp(int((h-top-122)/22),2,11);
    scrollMax=std::max(0,int(words.size())-count);
    offset=std::clamp(offset,0,scrollMax);
    const int visible=std::min(count,int(words.size()));
    const float height=top+std::max(2,visible)*22+90;
    const float x=std::floor((w-width)*.5f),y=std::floor((h-height)*.5f);
    const float l=x+inset,r=l+inner,b=y+height;
    panel={x,y,width,height};
    if(opening) {
        c.clear({15,17,22});
        c.dropShadow(panel,14,75,Color{79,94,115,36});
    } else c.fillRect({0,0,w,h},{2,4,8,168});
    c.dropShadow({x,y+8,width,height},14,26,{0,0,0,162});
    c.fillRoundRect(panel,13,{73,77,86});
    c.fillRoundRect({x+1,y+1,width-2,height-2},12,{30,33,40});
    c.glass({x+1,y+1,width-2,height-2},12,.31f);
    c.fillRect({x+14,y+1,width-28,1},{255,255,255,24});
    const float bars[]={6,15,22,12,5};
    for(int i=0;i<5;++i)c.fillRoundRect({l+4*i,y+29-bars[i]*.5f,2.5f,bars[i]},1.2f,{255,163,72});
    c.drawText("GHOVLZ",l+28,y+18,16,paper,true);
    const float start=l+40+c.textWidth("GHOVLZ",16,true);
    c.fillRect({start,y+22,1,15},{255,255,255,45});
    const char* group=kind==Kind::Trust?"Plug-in safety":kind==Kind::Restore?"Recovery":
                      kind==Kind::Discard?"Confirm changes":notice()?"Project files":"Project";
    c.drawText(group,start+12,y+20,13,low,true);
    for(int i=0;i<36;++i){
        const float t=i/35.f,amp=std::sin(3.14159f*t);
        const float size=1+amp*amp*(3+std::abs(std::cos(15*t)*std::cos(41*t))*16);
        c.fillRoundRect({r-148+3.f*i,y+29-size*.5f,1.6f,size},.7f,accent.withAlpha(128));
    }
    closeBox={r-19,y+14,30,30};
    const bool hotX=closeBox.contains(mx,my);
    if(hotX)c.fillRoundRect(closeBox,6,{65,69,78});
    for(int k:{-1,1})c.line(r-9,y+29-5*k,r+1,y+29+5*k,hotX?paper:low,1.5f);
    c.fillRect({l,y+53,inner,1},{255,255,255,24});
    float titleSize=23;
    while(titleSize>15 && c.textWidth(title,titleSize,true)>inner)--titleSize;
    c.drawText(title,l,y+62,titleSize,paper,true);
    if(!context.empty()){
        c.fillRoundRect({l,y+98,inner,32},5,{17,19,25});
        c.fillRoundRect({l,y+104,3,20},1.4f,accent);
        c.clipTitle(context,{l+12,y+98,inner-22,32},accent);
    }
    for(int i=0;i<visible;++i)c.drawText(words[i+offset],l,y+top+22*i,15,{202,207,218},false);
    if(scrollMax){
        const float rail=22.f*visible,grip=std::max(18.f,rail*visible/words.size());
        c.fillRoundRect({r-4,y+top,4,rail},2,{62,65,78});
        c.fillRoundRect({r-4,y+top+(rail-grip)*offset/scrollMax,4,grip},2,accent);
    }
    const float wide=std::max(112.f,std::ceil(c.textWidth(accept,15,true))+34.f);
    acceptBox={r-wide,b-60,wide,36};
    cancelBox={acceptBox.x-112,b-60,102,36};
    auto button=[&](Rect box,const std::string& text,int id){
        const bool hot=box.contains(mx,my);
        if(focus==id && !notice()) {
            c.fillRoundRect({box.x-3,box.y-3,box.w+6,box.h+6},9,accent.withAlpha(171));
            c.fillRoundRect({box.x-2,box.y-2,box.w+4,box.h+4},8,ink);
        }
        c.fillRoundRect(box,6,id?accent:hot?Color{83,88,99}:Color{58,62,73});
        c.glass(box,6,hot?.91f:.51f);
        if(pressed==id && hot)c.fillRoundRect(box,6,{0,0,0,38});
        c.drawText(text,box.x+(box.w-c.textWidth(text,15,true))*.5f,box.y+8,15,id?ink:paper,true);
    };
    if(!notice())button(cancelBox,"Cancel",0);
    button(acceptBox,accept,1);
    c.drawText(scrollMax?"Scroll for details":"Esc to close",l,b-50,13,muted,false);
}
}
