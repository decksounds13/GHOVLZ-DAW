#pragma once

#include "core/Assets.h"
#include <cstdint>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace ghovlz {

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    static Color argb(uint32_t v) {
        return Color{uint8_t((v >> 16) & 255), uint8_t((v >> 8) & 255), uint8_t(v & 255), uint8_t((v >> 24) & 255)};
    }
    Color withAlpha(uint8_t na) const { return Color{r, g, b, na}; }
};

enum class UiTheme { CoolDark, NeutralDark, WarmDark };
inline constexpr UiTheme defaultTheme=UiTheme::NeutralDark;
inline constexpr std::array<const char*,3> themeNames{"Cool Dark","Neutral Dark","Warm Dark"};

// Replace the built-in slate shades at drawing time. Track colors, meters,
// orange dial arcs, warning colors and image assets retain their own hues.
inline constexpr auto warmShades=[] {
    struct Stop { int level,r,g,b; };
    constexpr Stop stops[]={{0,0,0,0},{13,17,14,12},{18,23,19,16},{28,35,29,25},
        {41,51,43,38},{57,70,59,52},{85,100,87,77},{143,160,145,132},
        {180,196,182,168},{240,249,243,234},{255,255,255,255}};
    std::array<Color,256> ramp{};
    int k=1;
    for(int i=0;i<256;++i) {
        while(i>stops[k].level) ++k;
        auto a=stops[k-1], b=stops[k];
        auto mix=[=](int x,int y) {
            const int span=b.level-a.level;
            return uint8_t(x+((y-x)*(i-a.level)+span/2)/span);
        };
        ramp[i]={mix(a.r,b.r),mix(a.g,b.g),mix(a.b,b.b)};
    }
    return ramp;
}();

constexpr Color themeColor(Color c,UiTheme theme) {
    if(theme==UiTheme::CoolDark || c.r>c.g || c.g>c.b || c.b-c.r>35) return c;
    const auto level=uint8_t((c.r+3*c.g+c.b+2)/5);
    if(theme==UiTheme::NeutralDark) return {level,level,level,c.a};
    auto warm=warmShades[level];
    warm.a=c.a;
    return warm;
}

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

struct Image {
    int w = 0;
    int h = 0;
    std::vector<uint8_t> rgba;
};

Image loadImageRgba(const std::string& path);


// Drawing surface shared by the software raster backend and Direct2D.
// Coordinates are logical canvas units. A later Skia or Vulkan backend can implement the same calls.
struct Spectrum3D;
class Canvas {
public:
    UiTheme theme=defaultTheme;
    Color themed(Color c) const {return themeColor(c,theme);}
    virtual ~Canvas() = default;
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual const char* backendName() const = 0;

    virtual void begin() = 0;
    virtual void end() = 0;
    virtual void clear(Color color) = 0;
    virtual void fillRect(Rect r, Color color) = 0;
    virtual void strokeRect(Rect r, Color color, float thickness) = 0;
    virtual void fillRoundRect(Rect r, float radius, Color color) = 0;
    // Lighting only for raised chrome. Keep arrangement content flat.
    virtual void glass(Rect r,float radius,float opacity) {
        const int steps=8;
        for(int i=0;i<steps;i++) {
            const float edge=(i==0 || i==steps-1)?radius*.5f:0;
            const float y=r.y+r.h*i/steps;
            const float strength=opacity*(i<4?(4-i)*4:(i-3)*6);
            fillRect({r.x+edge,y,r.w-2*edge,r.y+r.h*(i+1)/steps-y},
                     i<4?Color{255,255,255,uint8_t(strength)}:Color{0,0,0,uint8_t(strength)});
        }
    }
    virtual void clipTitle(const std::string& name,Rect r,Color ink) {
        std::string t=name;
        if(textWidth(t,14,true)>r.w) {
            while(!t.empty() && textWidth(t+"...",14,true)>r.w) {
                auto pos=t.size()-1;
                while(pos && (t[pos]&192)==128) --pos;
                t.resize(pos);
            }
            if(t.empty()) return;
            t+="...";
        }
        drawText(t,r.x,r.y+(r.h-14)*.5f,14,ink,true);
    }
    virtual void fillEllipse(float cx, float cy, float rx, float ry, Color color) = 0;
    virtual void line(float x0, float y0, float x1, float y1, Color color, float thickness) = 0;
    virtual void arc(float cx, float cy, float radius, float a0, float a1, Color color, float thickness) = 0;
    virtual void clip(Rect r) = 0;
    virtual void resetClip() = 0;
    virtual void drawText(const std::string& text, float x, float y, float size, Color color, bool bold) = 0;
    virtual float textWidth(const std::string& text, float size, bool bold) const = 0;
    virtual void dropShadow(Rect r, float radius, float blur, Color color) = 0;
    virtual void blurRect(const std::string& cacheKey, Rect r, float sigma) = 0;
    virtual void drawImage(const Image& image, Rect src, Rect dst) = 0;
    // Dynamic pixels must bypass immutable artwork caches.
    virtual void drawLiveImage(const Image& image,Rect dst) {
        drawImage(image,{0,0,float(image.w),float(image.h)},dst);
    }
    virtual bool drawSpectrum3D(const Spectrum3D&,Rect) {return false;}
    virtual bool savePng(const std::string& path) = 0;
};

std::unique_ptr<Canvas> makeSoftwareCanvas(int width, int height);
const uint8_t* softwarePixels(Canvas& canvas);

} // namespace ghovlz
