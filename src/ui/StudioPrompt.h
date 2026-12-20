#pragma once
#include "ui/Canvas.h"
namespace ghovlz {
enum class PromptKind { Confirm, Trust, Discard, Restore, Result, Error };
struct StudioPrompt {
    using Kind=PromptKind;
    Kind kind;
    std::string title,message,accept,context;
    Rect panel{},cancelBox{},acceptBox{},closeBox{};
    int offset=0,scrollMax=0,focus=0,pressed=-1;
    float mx=-1,my=-1;
    bool notice() const {return kind==Kind::Result || kind==Kind::Error;}
    int hit(float x,float y) const;
    void paint(Canvas&,bool opening);
};
}
