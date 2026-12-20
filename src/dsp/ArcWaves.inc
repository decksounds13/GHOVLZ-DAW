// Wavetable patches use the clean oscillator defaults. Keep Init Saw last.
const auto clean=all.back().params;
auto waves=[&](const char* name,const char* character,const char* tags,const Patch& changes) {
    ArcPreset preset{name,derive(clean,changes),ArcBank::Waves,character,std::string("wavetable wt ")+tags};
    all.insert(all.end()-1,std::move(preset));
};
waves("Hollow Wobble","Bass   /   Band-pass sweep","bp bandpass wobble dubstep growl bass",{
        {"osc1wave",4},{"osc1table",1},{"osc1level",.76f},{"osc1pos",.43f},{"osc1wtLfo",.32f},
            {"osc1wtEnv",.2f},{"osc1warp",1},{"osc1amount",.18f},{"osc2wave",4},{"osc2table",2},
            {"osc2semi",12},{"osc2pos",.50f},{"osc2wtLfo",-.35f},{"osc2level",.22f},{"osc2pan",0},
            {"osc3wave",3},{"osc3level",.15f},{"osc3semi",0},{"sublevel",.26f},
            {"fm21",.28f},{"fm31",.11f},{"fmEnv",.3f},{"ampA",4},{"ampD",660},{"ampS",.88f},{"ampR",96},
            {"modA",25},{"modD",275},{"modS",.17f},{"modR",128},{"lfoWave",1},{"lfoRate",4.66667f},
            {"lfoCut",1.43f},{"lfoAmp",.16f},{"type1",3},{"cut1",520},{"res1",.64f},{"drive1",5},
            {"env1",.89f},{"key1",.53f},{"type2",1},{"cut2",156},{"res2",.2f},{"env2",0},
            {"key2",.5f},{"rout",1},{"mode",1},{"legato",1},{"glide",55},{"pressureCut",1.25f},
            {"fx0on",1},{"fx0drive",8},{"fx0mix",.34f},{"output",-8}});
waves("Hollow Response","Bass   /   Short answer","response wobble dubstep bass vowel",{
        {"ampA",8},{"ampACurve",0},{"ampD",270},{"ampDCurve",0},{"ampR",40},
        {"ampRCurve",-0.35f},{"ampS",0.83f},{"cut1",840},{"cut2",3400},{"detune",6},
        {"drive1",6},{"drive2",0},{"env1",1.3f},{"env2",0.7f},{"fm21",0.22f},
        {"fm31",0.08f},{"fm32",0.1f},{"fmEnv",0},{"fx0drive",10},{"fx0highSplit",3200},
        {"fx0lowSplit",180},{"fx0mix",0.68f},{"fx0on",1},{"fx0routing",2},{"fx0s1bias",0},
        {"fx0s1cut",20000},{"fx0s1drive",4},{"fx0s1level",-3},{"fx0s1on",1},{"fx0s1shape",2},
        {"fx0s2bias",0},{"fx0s2cut",20000},{"fx0s2drive",2},{"fx0s2level",-3},{"fx0s2on",1},
        {"fx0s2shape",3},{"fx0s3bias",0},{"fx0s3cut",20000},{"fx0s3drive",2},{"fx0s3level",-3},
        {"fx0s3on",1},{"fx0s3shape",4},{"fx0tone",0},{"fx1depth",0.32f},{"fx1mix",0.33f},
        {"fx1on",1},{"fx1rate",0.37f},{"fx1style",0},{"fx2feedback",0.25f},{"fx2mix",0.16f},
        {"fx2on",0},{"fx2time",234},{"fx3damp",0.34f},{"fx3mix",0.14f},{"fx3on",0},
        {"fx3size",0.68f},{"glide",0},{"key1",0.09f},{"key2",0},{"legato",1},
        {"lfoAmp",0},{"lfoCut",0},{"lfoPitch",0},{"lfoRate",4.8f},{"lfoWave",0},
        {"lfoWidth",0},{"modA",36},{"modACurve",0},{"modD",80},{"modDCurve",0},
        {"modR",65},{"modRCurve",-0.22f},{"modS",0.03f},{"mode",1},{"noise",0.13f},
        {"order",0},{"osc1amount",0.27f},{"osc1fine",0},{"osc1level",0.86f},{"osc1pan",0},
        {"osc1pos",0.27f},{"osc1semi",0},{"osc1table",2},{"osc1warp",1},{"osc1wave",4},
        {"osc1width",0.5f},{"osc1wtEnv",0.41f},{"osc1wtLfo",0.035f},{"osc2amount",0},{"osc2fine",4},
        {"osc2level",0.31f},{"osc2pan",0},{"osc2pos",0.56f},{"osc2semi",12},{"osc2table",1},
        {"osc2warp",0},{"osc2wave",4},{"osc2width",0.29f},{"osc2wtEnv",-0.37f},{"osc2wtLfo",0},
        {"osc3amount",0},{"osc3fine",0},{"osc3level",0},{"osc3pan",0},{"osc3pos",0.5f},
        {"osc3semi",12},{"osc3table",0},{"osc3warp",0},{"osc3wave",3},{"osc3width",0.5f},
        {"osc3wtEnv",0},{"osc3wtLfo",0},{"output",-5},{"pitchCurve",0},{"pitchEnv",0},
        {"pitchTime",80},{"pressureCut",1},{"res1",0.54f},{"res2",0.3f},{"rout",0},
        {"spread",0.6f},{"sublevel",0},{"suboct",0},{"subwave",0},{"type1",3},
        {"type2",1},{"unison",0},{"velocity",0.55f}});
waves("Hollow Growl","Bass   /   Original center layer","wobble dubstep growl bass",{
        {"ampA",14},{"ampACurve",0},{"ampD",270},{"ampDCurve",0},{"ampR",45},
        {"ampRCurve",-0.35f},{"ampS",0.92f},{"cut1",620},{"cut2",4200},{"detune",6},
        {"drive1",6},{"drive2",0},{"env1",0.53f},{"env2",0},{"fm21",0.236f},
        {"fm31",0.17f},{"fm32",0.16f},{"fmEnv",0.94f},{"fx0drive",6},{"fx0highSplit",3200},
        {"fx0lowSplit",180},{"fx0mix",0.52f},{"fx0on",1},{"fx0routing",1},{"fx0s1bias",0},
        {"fx0s1cut",20000},{"fx0s1drive",7},{"fx0s1level",-3},{"fx0s1on",1},{"fx0s1shape",3},
        {"fx0s2bias",0},{"fx0s2cut",20000},{"fx0s2drive",2},{"fx0s2level",-3},{"fx0s2on",1},
        {"fx0s2shape",0},{"fx0s3bias",0},{"fx0s3cut",20000},{"fx0s3drive",2},{"fx0s3level",-3},
        {"fx0s3on",0},{"fx0s3shape",4},{"fx0tone",0},{"fx1depth",0.32f},{"fx1mix",0.17f},
        {"fx1on",0},{"fx1rate",0.37f},{"fx1style",0},{"fx2feedback",0.25f},{"fx2mix",0.16f},
        {"fx2on",0},{"fx2time",234},{"fx3damp",0.34f},{"fx3mix",0.14f},{"fx3on",0},
        {"fx3size",0.68f},{"glide",0},{"key1",0.12f},{"key2",0.12f},{"legato",0},
        {"lfoAmp",0},{"lfoCut",0.09f},{"lfoPitch",0},{"lfoRate",2.166667f},{"lfoWave",1},
        {"lfoWidth",0},{"modA",45},{"modACurve",0},{"modD",118},{"modDCurve",0},
        {"modR",415},{"modRCurve",-0.22f},{"modS",0.07f},{"mode",1},{"noise",0.075f},
        {"order",0},{"osc1amount",0.3f},{"osc1fine",0},{"osc1level",0.84f},{"osc1pan",0},
        {"osc1pos",0.432f},{"osc1semi",0},{"osc1table",1},{"osc1warp",3},{"osc1wave",4},
        {"osc1width",0.5f},{"osc1wtEnv",0.15f},{"osc1wtLfo",0},{"osc2amount",0},{"osc2fine",5},
        {"osc2level",0.35f},{"osc2pan",0},{"osc2pos",0.55f},{"osc2semi",12},{"osc2table",3},
        {"osc2warp",0},{"osc2wave",4},{"osc2width",0.5f},{"osc2wtEnv",0.18f},{"osc2wtLfo",0},
        {"osc3amount",0},{"osc3fine",0},{"osc3level",0.09f},{"osc3pan",0},{"osc3pos",0.5f},
        {"osc3semi",0},{"osc3table",0},{"osc3warp",0},{"osc3wave",3},{"osc3width",0.5f},
        {"osc3wtEnv",0},{"osc3wtLfo",0},{"output",-5.5f},{"pitchCurve",0},{"pitchEnv",0},
        {"pitchTime",80},{"pressureCut",1},{"res1",0.44f},{"res2",0.43f},{"rout",0},
        {"spread",0.6f},{"sublevel",0},{"suboct",0},{"subwave",0},{"type1",3},
        {"type2",1},{"unison",0},{"velocity",0.55f}});
const Patch growl{
    {"osc1wave",4},{"osc1table",14},{"osc1pos",.27f},{"osc1wtEnv",.40f},{"osc1level",.57f},
    {"osc2wave",4},{"osc2table",13},{"osc2pos",.58f},{"osc2level",.24f},{"osc2semi",0},{"osc2fine",6},{"osc2pan",0},
    {"noise",.50f},{"fm21",.12f},{"ampA",69},{"ampD",254},{"ampS",.75f},{"ampR",52},
    {"modA",68},{"modD",238},{"modS",.04f},{"modR",69},{"type1",6},{"cut1",344},{"key1",0},
    {"res1",.77f},{"env1",1.1f},{"drive1",17},{"type2",1},{"cut2",5350},{"env2",.16f},{"res2",.21f},
    {"key2",0},{"drive2",0},{"lfoPitch",0},{"mode",1},{"pressureCut",.77f},{"velocity",.48f},{"output",-5}
};
waves("Sand Formant","Bass   /   Grain sweep","wobble dubstep vowel bass sand noise",derive(growl,{
    {"osc1table",13},{"osc1level",.92f},{"osc1pos",.28f},{"osc1wtEnv",.38f},{"osc2table",14},{"osc2level",.36f},
    {"noise",.1f},{"type1",3},{"cut1",474},{"res1",.69f},{"env1",.69f},{"drive1",7},{"output",-7}}));
// Drop voices share the same envelope routing and third-party-free source.
const Patch snarl=derive(growl,{
    {"ampA",97},{"ampACurve",-0.18f},{"ampD",178},{"ampDCurve",0.25f},{"ampR",111},
    {"ampS",0.31f},{"cut1",263},{"cut2",316},{"drive1",16},{"drive2",9},
    {"env1",0.28f},{"env2",1.24f},{"fm21",0.036f},{"fx1on",1},{"fx1depth",0.16f},
    {"fx1mix",0.18f},{"fx3on",1},{"fx3mix",0.25f},{"fx3size",0.32f},{"fx3damp",0.28f},
    {"modA",4},{"modACurve",-0.5f},{"modD",437},{"modDCurve",1},{"modS",0.025f},
    {"noise",0.42f},{"osc1level",0.63f},{"osc1pos",0.16f},{"osc1table",13},{"osc1wtEnv",0.45f},
    {"osc2fine",0.4f},{"osc2level",0.21f},{"osc2semi",12},{"osc2table",1},{"osc2wtEnv",0.26f},
    {"output",-5},{"res1",0.67f},{"res2",0.67f},{"type1",7},{"type2",6}});
waves("Throat Crush","Bass   /   Driven vowels","wobble dubstep bass noise formant growl",derive(snarl,{
    {"cut1",318},{"cut2",4100},{"drive1",10},{"drive2",0},{"env1",1.22f},
    {"env2",0.08f},{"noise",0.84f},{"osc1level",0.15f},{"osc1table",14},{"osc2level",0.04f},
    {"res1",0.72f},{"res2",0.22f},{"type1",6},{"type2",1}}));
waves("Room Bark","Bass   /   Measured swell","wobble bass noise room reverb comb",derive(snarl,{
    {"ampA",126},{"ampD",34},{"ampR",147},{"ampS",0.62f},{"noise",0.51f},
    {"osc1level",0.36f},{"osc1table",14},{"output",-6}}));
waves("Air Whistle","FX   /   Vowel noise","noise whistle air color formant",derive(growl,{
    {"osc1level",.08f},{"osc2level",0},{"noise",.97f},{"type1",6},{"res1",.91f},{"key1",.75f},
    {"cut1",820},{"env1",1.33f},{"modA",144},{"modD",670},{"ampA",41},{"ampR",291},{"mode",0},
    {"fx1on",1},{"fx1mix",.27f},{"fx3on",1},{"fx3mix",.23f},{"output",-4}}));
waves("Wake Snarl","Bass   /   Vowel drop","wobble dubstep growl bass vowel drop",snarl);
