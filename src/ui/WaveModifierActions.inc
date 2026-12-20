// Included after commit() and range(). The displayed and playable keys are
// updated together on release, never on intermediate slider moves.
void waveModifierCommit(Studio& s,WaveEdit& w,WaveTable table,bool flatten=false) {
    if(!renderWaveModifiers(table)) {w.message="Could not render layers";return;}
    if(flatten) flattenWaveModifiers(table);
    const int count=int(table.modifiers.size());
    w.modifierIndex=std::clamp(w.modifierIndex,0,std::max(0,count-1));
    if(commit(s,w,std::move(table))) w.menu=flatten?0:3;
}
void waveModifierRelease(Studio& s,WaveEdit& w) {
    const int drag=w.modifierDrag;
    w.modifierDrag=-1;
    if(drag<201 || drag>203 || w.modifierIndex<0 || w.modifierIndex>=int(w.data().modifiers.size())) return;
    auto table=w.data();
    auto& layer=table.modifiers[w.modifierIndex];
    auto& v=drag==201?layer.start:drag==202?layer.end:layer.mix;
    if(v==w.modifierValue) return;
    v=clamp01(w.modifierValue);
    table.editSource=false;
    waveModifierCommit(s,w,std::move(table));
}
void waveModifierAction(Studio& s,WaveEdit& w,const Target& h,bool right) {
    const int cmd=h.index;
    w.menu=3;
    if(cmd==0) {w.menu=0;w.modifierPicker=false;return;}
    const int count=int(w.data().modifiers.size());
    if(cmd==1) {w.modifierPicker=!w.modifierPicker && count<waveLayerLimit;return;}
    w.modifierPicker=false;
    w.modifierIndex=std::clamp(w.modifierIndex,0,std::max(0,count-1));
    if(cmd>=10 && cmd<10+count) {w.modifierIndex=cmd-10;return;}
    if(cmd>=201 && cmd<=203 && count) {
        w.modifierDrag=cmd;
        s.drag=h;waveMove(s,s.mx,s.my);
        return;
    }
    auto table=w.data();
    auto& layers=table.modifiers;
    if(cmd==3 && count) {
        table.editSource=!table.editSource;
        const bool source=table.editSource;
        waveModifierCommit(s,w,std::move(table));
        if(source) w.menu=0;
        return;
    }
    table.editSource=false;
    if(cmd==2) {
        if(count+3>waveLayerLimit) {w.message="Free three slots to add Noise / Drive / Vowel";return;}
        for(auto type:{WaveLayer::Noise,WaveLayer::Drive,WaveLayer::Vowel})
            layers.push_back(newWaveModifier(type));
        w.modifierIndex=count+2;
    } else if(cmd==4 && count) {waveModifierCommit(s,w,std::move(table),true);return;}
    else if(cmd>=300 && cmd<300+int(waveLayerNames.size()) && count<waveLayerLimit) {
        layers.push_back(newWaveModifier(WaveLayer(cmd-300)));
        w.modifierIndex=count;
    } else if(cmd>=100 && cmd<140 && cmd%10<count) {
        int i=cmd%10;
        w.modifierIndex=i;
        if(cmd<110) layers[i].enabled=!layers[i].enabled;
        else if(cmd<130) {
            int j=i+(cmd<120?-1:1)*(right?-1:1);
            if(j<0 || j>=count) return;
            std::swap(layers[i],layers[j]);w.modifierIndex=j;
        } else layers.erase(layers.begin()+i);
    } else if(count) {
        auto& layer=layers[w.modifierIndex];
        if(cmd==204) {layer.first=0;layer.last=255;}
        else if(cmd==205) {
            if(w.scope==1) range(w,layer.first,layer.last);
            else layer.first=layer.last=w.frame;
        } else if(cmd==206) std::swap(layer.start,layer.end);
        else if(cmd==207) layer.end=layer.start;
        else return;
    } else return;
    waveModifierCommit(s,w,std::move(table));
}
