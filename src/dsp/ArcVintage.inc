// One pitch source, phase-locked saw and variable-width pulse, divided square
// sub. Width comes from the wet path rather than detuned unison voices.
const auto juno=derive(dry,{
    {"osc1wave",1},{"osc1width",.36f},{"osc1level",.6f},{"osc2wave",0},{"osc2level",.22f},
    {"subwave",2},{"sublevel",.13f},{"lfoRate",.31f},{"lfoWave",1},{"lfoWidth",.16f},
    {"type2",2},{"cut2",93},{"fx1on",1},{"fx1style",1},{"fx1rate",.48f},
    {"fx1depth",.74f},{"fx1mix",.44f},{"ampS",.88f},{"velocity",.25f}
});
patch(ArcBank::Juno,"June Strings","60   /   PWM strings","juno juno-60 juno60 roland pad strings pwm warm chorus",juno,-12,{
    {"ampA",315},{"ampACurve",-.2f},{"ampR",1630},{"modA",530},{"modD",2400},{"modS",.47f},
    {"cut1",1210},{"env1",1.65f},{"res1",.15f},{"cut2",126},{"lfoRate",.23f},{"noise",.005f},
    {"fx3on",1},{"fx3size",.8f},{"fx3mix",.21f}});
patch(ArcBank::Juno,"Mist Keys","106   /   Soft keys","juno juno-106 juno106 roland keys soft chorus electric piano",juno,-6,{
    {"osc1width",.23f},{"osc2level",.1f},{"sublevel",.21f},{"lfoWidth",.05f},{"cut1",560},
    {"env1",2.65f},{"modD",610},{"modS",.09f},{"ampA",12},{"ampD",1740},{"ampS",.28f},
    {"ampR",670},{"velocity",.78f},{"fx1rate",.83f},{"fx1depth",.44f},{"fx3on",1},{"fx3mix",.17f}});
patch(ArcBank::Juno,"Rubber Sub","60   /   Square bass","juno juno-60 juno60 roland bass sub square dry",juno,-9,{
    {"osc1wave",0},{"osc1level",.69f},{"osc2level",0},{"sublevel",.38f},{"type2",0},
    {"cut1",238},{"key1",.27f},{"env1",3.7f},{"res1",.35f},{"modD",245},{"modS",.05f},
    {"ampD",430},{"ampS",.64f},{"ampR",79},{"fx1on",0},{"lfoWidth",0}});
patch(ArcBank::Juno,"Boardwalk","106   /   Brass stab","juno juno-106 juno106 roland brass stab funk chorus",juno,-7,{
    {"osc1level",.24f},{"osc2level",.84f},{"lfoWidth",.09f},{"cut1",725},{"env1",3.25f},
    {"modA",54},{"modD",356},{"modS",.23f},{"ampA",22},{"ampD",640},{"ampS",.51f},
    {"ampR",212},{"fx1rate",.89f},{"fx1depth",.61f},{"fx1mix",.35f}});
patch(ArcBank::Juno,"Milk Glass","60   /   Filter pluck","juno juno60 juno-60 roland pluck harp sequence arp chorus",juno,-6,{
    {"osc1width",.19f},{"osc2level",.28f},{"lfoWidth",.075f},{"cut1",308},{"res1",.48f},
    {"env1",4.3f},{"modA",1},{"modD",330},{"modS",0},{"ampA",2},{"ampD",640},{"ampS",.05f},
    {"ampR",370},{"fx2on",1},{"fx2time",322},{"fx2mix",.19f},{"fx2feedback",.34f}});
patch(ArcBank::Juno,"Velour Pad","106   /   Slow sweep","juno juno106 juno-106 roland pad warm sweep pwm chorus",juno,-13,{
    {"osc1level",.72f},{"osc2level",.15f},{"osc1width",.49f},{"sublevel",.17f},{"lfoRate",.13f},
    {"lfoWidth",.28f},{"cut1",485},{"res1",.25f},{"env1",2.1f},{"modA",1650},{"modD",2900},
    {"modS",.33f},{"modR",2200},{"ampA",735},{"ampR",2650},{"fx1mix",.49f},
    {"fx3on",1},{"fx3size",.89f},{"fx3damp",.52f},{"fx3mix",.26f}});
patch(ArcBank::Juno,"Arcade Organ","60   /   Octave gate","juno juno60 juno-60 roland organ square keys chorus",juno,-16,{
    {"osc1width",.5f},{"osc2level",0},{"lfoWidth",0},{"sublevel",.28f},{"cut1",2450},{"env1",0},
    {"ampA",3},{"ampS",1},{"ampR",52},{"lfoRate",5.6f},{"lfoAmp",.13f},{"fx1rate",1.34f},
    {"fx1depth",.38f},{"fx1mix",.31f}});
patch(ArcBank::Juno,"Pool Lights","106   /   PWM lead","juno juno106 juno-106 roland lead pulse pwm portamento",juno,-8,{
    {"osc1width",.31f},{"osc2level",0},{"sublevel",.09f},{"lfoWidth",.22f},{"lfoRate",.84f},
    {"cut1",1530},{"env1",1.2f},{"modA",92},{"modD",890},{"mode",1},{"glide",78},
    {"ampR",244},{"fx1mix",.28f},{"fx2on",1},{"fx2time",245},{"fx2mix",.23f}});

// Broad dual layers with a little sine below the upper partials. Slow filter
// attacks leave space for pressure to lift the held note into the foreground.
const auto score=derive(dry,{
    {"osc1pan",-.43f},{"osc2pan",.43f},{"osc1level",.52f},{"osc2wave",0},{"osc2level",.49f},
    {"osc1fine",4},{"osc2fine",-5},{"osc3semi",0},{"osc3level",.12f},{"noise",.009f},
    {"type1",1},{"type2",2},{"cut2",100},{"res2",.18f},{"cut1",575},{"env1",2.65f},
    {"modS",.35f},{"modR",2100},{"ampS",.84f},{"ampR",2500},{"pressureCut",2.65f},
    {"lfoRate",4.7f},{"lfoPitch",.053f},{"fx2on",1},{"fx2time",423},{"fx2mix",.18f},
    {"fx2feedback",.4f},{"fx3on",1},{"fx3size",.96f},{"fx3mix",.34f},{"fx3damp",.32f}
});
patch(ArcBank::Cinema,"Offworld Brass","CS-80   /   Pressure brass","cinema cinematic blade-runner cs80 cs-80 yamaha brass swell expressive aftertouch",score,-11,{
    {"osc1level",.61f},{"osc2level",.55f},{"osc3level",.17f},{"sublevel",.1f},{"res1",.32f},
    {"cut1",380},{"cut2",110},{"env1",3.4f},{"env2",.5f},{"ampA",365},{"ampACurve",-.29f},
    {"modA",730},{"modACurve",.18f},{"modD",2480},{"modS",.25f},{"ampR",3070},{"ampRCurve",-.19f},
    {"fx3mix",.4f},{"fx3size",.989f},{"fx2time",545}});
patch(ArcBank::Cinema,"Rain Piano","CS-80   /   Sine keys","cinema blade-runner cs-80 cs80 yamaha piano keys rain soft",score,-4,{
    {"osc1wave",2},{"osc2wave",3},{"osc2semi",12},{"osc2level",.17f},{"osc3semi",19},{"osc3level",.09f},
    {"noise",.002f},{"cut1",1190},{"env1",2.8f},{"ampA",8},{"ampD",2550},{"ampS",.065f},
    {"ampR",1240},{"modA",3},{"modD",415},{"modS",.06f},{"velocity",.89f},{"lfoPitch",.021f},
    {"fx2time",371},{"fx2mix",.14f}});
patch(ArcBank::Cinema,"Glass District","FM   /   Distant bells","cinema blade-runner fm bell chime glass dx dx7 yamaha",score,-6,{
    {"osc1wave",3},{"osc2wave",3},{"osc1fine",0},{"osc2semi",26},{"osc2fine",32},{"osc2level",0},
    {"osc3semi",33},{"osc3fine",-41},{"osc3level",.027f},{"osc1pan",0},{"noise",0},{"cut2",220},
    {"fm21",3.1f},{"fm31",1.15f},{"fm32",.42f},{"fmEnv",1},{"cut1",3400},{"env1",1.6f},
    {"modA",1},{"modD",790},{"modS",0},{"ampA",1.3f},{"ampD",3870},{"ampS",.015f},{"ampR",3140},
    {"lfoPitch",.012f},{"fx2feedback",.49f},{"fx3mix",.43f},{"fx1on",1},{"fx1style",1},{"fx1mix",.21f}});
patch(ArcBank::Cinema,"Rooftop Horn","CS-80   /   Singing lead","cinema blade-runner cs80 cs-80 yamaha lead horn glide aftertouch",score,-4,{
    {"mode",1},{"glide",166},{"osc2wave",1},{"osc2width",.31f},{"osc2level",.29f},{"sublevel",.08f},
    {"ampA",107},{"modA",240},{"modD",1250},{"modS",.23f},{"ampR",1530},{"cut1",710},{"res1",.36f},
    {"lfoRate",5.2f},{"lfoPitch",.085f},{"fx2time",490},{"fx2mix",.27f},{"fx3mix",.31f}});
patch(ArcBank::Cinema,"City of Ash","CS-80   /   Dark drone","cinema blade-runner cs80 cs-80 yamaha drone bass pad dark ambient",score,-3,{
    {"osc2semi",7},{"osc2level",.22f},{"osc3semi",12},{"sublevel",.34f},{"noise",.095f},{"cut2",46},
    {"ampA",1230},{"ampR",5210},{"modA",2750},{"modD",4200},{"modS",.22f},{"modR",4100},
    {"cut1",347},{"res1",.39f},{"env1",1.64f},{"lfoPitch",.065f},{"lfoRate",.084f},
    {"lfoCut",.6f},{"fx2time",734},{"fx2mix",.22f},{"fx3mix",.42f},{"fx3damp",.55f}});
patch(ArcBank::Cinema,"Orion Strings","Ensemble   /   High strings","cinema blade-runner solina ensemble strings pad space chorus",score,-5,{
    {"osc2wave",1},{"osc2width",.21f},{"osc2level",.28f},{"osc3wave",0},{"osc3semi",12},
    {"osc3level",.19f},{"unison",1},{"detune",6.5f},{"spread",.55f},{"cut2",244},{"cut1",1510},
    {"env1",1.45f},{"ampA",670},{"ampR",3310},{"modA",970},{"modD",2000},{"lfoWidth",.04f},
    {"fx1on",1},{"fx1style",1},{"fx1rate",.67f},{"fx1depth",.9f},{"fx1mix",.43f},{"fx2on",0}});
patch(ArcBank::Cinema,"Replicant","Analog   /   Bass pulse","cinema blade-runner sequence pulse bass arp soundtrack",score,-4,{
    {"osc1wave",1},{"osc1width",.28f},{"osc2level",.35f},{"sublevel",.31f},{"cut2",38},
    {"cut1",258},{"env1",3.6f},{"res1",.51f},{"modA",3},{"modD",340},{"modS",0},{"ampA",4},
    {"ampD",510},{"ampS",.12f},{"ampR",248},{"modR",275},{"lfoRate",.37f},{"lfoCut",.2f},
    {"fx2time",375},{"fx2feedback",.46f},{"fx2mix",.32f},{"fx3mix",.22f}});
patch(ArcBank::Cinema,"Neon Choir","Dual filter   /   Voices","cinema blade-runner choir vocal pad ambient formant",score,-6,{
    {"type1",3},{"type2",3},{"rout",1},{"cut1",640},{"cut2",1180},{"key1",.17f},
    {"res1",.73f},{"res2",.8f},{"env1",.62f},{"env2",-.23f},{"osc3level",0},{"noise",.043f},
    {"lfoRate",.18f},{"lfoCut",.08f},{"ampA",760},{"ampR",3160},{"modA",1310},{"modD",3700},
    {"modS",.34f},{"fx1on",1},{"fx1style",1},{"fx1mix",.37f},{"fx3mix",.4f}});

// Early polysynths, string machines and one digital classic.
const auto poly=derive(dry,{
    {"osc1level",.52f},{"osc2wave",0},{"osc2level",.47f},{"osc1fine",4},{"osc2fine",-5},
    {"osc1pan",-.27f},{"osc2pan",.27f},{"lfoRate",.26f},{"lfoPitch",.033f},
    {"fx3on",1},{"fx3mix",.18f},{"fx3size",.71f}
});
patch(ArcBank::Poly,"Arena Brass","OB-Xa   /   Saw brass","poly oberheim ob-xa obxa ob-x brass jump stab saw",poly,-13,{
    {"type1",1},{"cut1",925},{"env1",2.53f},{"res1",.19f},{"modA",33},{"modD",600},{"modS",.33f},
    {"ampA",8},{"ampD",790},{"ampS",.76f},{"ampR",145},{"lfoPitch",.021f},{"velocity",.22f}});
patch(ArcBank::Poly,"Silk Fifths","Prophet-5   /   Chord pad","poly prophet prophet5 prophet-5 sequential pad fifth strings detuned",poly,-9,{
    {"osc2semi",7},{"osc2level",.31f},{"osc3wave",0},{"osc3semi",12},{"osc3level",.13f},
    {"cut1",846},{"env1",1.76f},{"ampA",425},{"ampR",1920},{"modA",820},{"modD",2140},{"modS",.41f},
    {"lfoCut",.27f},{"fx3size",.86f},{"fx3mix",.29f}});
patch(ArcBank::Poly,"Europa","Jupiter-8   /   Wide strings","poly jupiter jupiter8 jupiter-8 roland strings unison pad",poly,-6,{
    {"osc2wave",1},{"osc2width",.35f},{"osc2level",.29f},{"osc3wave",0},{"osc3level",.17f},
    {"ampA",168},{"ampR",1290},{"modA",380},{"modD",1720},{"modS",.51f},{"cut1",1680},
    {"env1",1.42f},{"type2",2},{"cut2",135},{"lfoWidth",.18f},{"unison",2},{"detune",9},
    {"spread",.82f},{"fx3mix",.23f}});
patch(ArcBank::Poly,"Pocket Clav","Prophet-5   /   Muted keys","poly prophet prophet5 prophet-5 sequential keys funk clav pluck",poly,-8,{
    {"osc1wave",1},{"osc1width",.18f},{"osc2semi",12},{"osc2level",.21f},{"cut1",441},
    {"res1",.37f},{"env1",4.4f},{"ampA",1},{"ampD",392},{"ampS",.085f},{"ampR",64},
    {"modA",1},{"modD",162},{"modS",.025f},{"velocity",.83f},{"drive1",3},{"fx3mix",.095f}});
patch(ArcBank::Poly,"Borealis","OB-8   /   Filter sweep","poly oberheim ob-8 ob8 sweep pad resonant space",poly,-9,{
    {"osc1fine",9},{"osc2fine",-9},{"cut1",300},{"res1",.52f},{"env1",4.7f},{"ampA",508},
    {"ampR",2650},{"modA",2150},{"modD",3850},{"modS",.18f},{"modR",2350},{"lfoRate",.09f},
    {"lfoCut",.5f},{"fx2on",1},{"fx2time",442},{"fx2mix",.18f},{"fx3mix",.31f}});
patch(ArcBank::Poly,"String Machine","Solina   /   Viola ensemble","poly arp solina strings viola cello ensemble chorus disco",poly,-12,{
    {"osc1level",.75f},{"osc2semi",12},{"osc2level",.31f},{"subwave",2},{"sublevel",.08f},
    {"type1",1},{"cut1",3850},{"type2",2},{"cut2",215},{"env1",0},{"ampA",102},{"ampR",630},
    {"ampS",1},{"velocity",.1f},{"lfoRate",5.3f},{"lfoPitch",.064f},{"fx1on",1},{"fx1style",1},
    {"fx1rate",1.13f},{"fx1depth",.8f},{"fx1mix",.5f},{"fx3mix",.19f}});
patch(ArcBank::Poly,"Midnight Tines","DX   /   Electric piano","poly dx7 dx-7 dx yamaha fm keys electric piano ep tines",poly,-5,{
    {"osc1wave",3},{"osc1fine",0},{"osc1pan",0},{"osc2wave",3},{"osc2level",0},{"osc2semi",12},
    {"osc2fine",1},{"osc3wave",3},{"osc3semi",33},{"osc3fine",68},{"osc3level",.015f},
    {"fm21",.46f},{"fm31",1.82f},{"fmEnv",1},{"type1",1},{"cut1",1920},{"env1",2.35f},
    {"ampA",2},{"ampD",3120},{"ampS",.08f},{"ampR",485},{"modA",1},{"modD",537},{"modS",0},
    {"lfoRate",4.1f},{"lfoAmp",.18f},{"lfoPitch",0},{"velocity",.91f},{"fx1on",1},{"fx1style",1},
    {"fx1rate",.37f},{"fx1depth",.36f},{"fx1mix",.24f},{"fx3mix",.21f}});
patch(ArcBank::Poly,"Motorik","Jupiter-8   /   Syncopation","poly jupiter-8 jupiter8 jupiter roland pluck arp sequence delay",poly,-6,{
    {"osc1wave",1},{"osc1width",.28f},{"osc2semi",-12},{"osc2level",.24f},
    {"cut1",500},{"env1",3.7f},{"res1",.39f},{"ampA",4},{"ampD",384},{"ampS",.1f},{"ampR",147},
    {"modA",2},{"modD",236},{"modS",0},{"lfoWidth",.13f},{"fx2on",1},{"fx2time",346},
    {"fx2feedback",.44f},{"fx2mix",.31f},{"fx3mix",.14f}});

// Centred mono voices. Keep the low end clear of chorus and reverb.
const auto mono=derive(dry,{
    {"mode",1},{"glide",58},{"ampA",4},{"ampR",108},{"modR",171},{"ampS",.76f},
    {"cut1",298},{"env1",3.2f},{"drive1",4},{"modD",380},{"modS",.14f}
});
patch(ArcBank::Mono,"Model Bass","Minimoog   /   Round bass","mono moog minimoog model-d modeld bass round ladder",mono,-12,{
    {"osc1level",.65f},{"osc2wave",0},{"osc2fine",-6},{"osc2level",.46f},{"osc3wave",2},
    {"osc3semi",-12},{"osc3level",.39f},{"cut1",224},{"env1",3.38f},{"key1",.32f},
    {"res1",.23f},{"modD",340},{"ampD",540},{"ampR",98},{"drive1",6}});
patch(ArcBank::Mono,"Silk Ribbon","Minimoog   /   Glide lead","mono moog minimoog model-d modeld lead glide portamento smooth",mono,-8,{
    {"osc1wave",2},{"osc2wave",1},{"osc2width",.26f},{"osc2level",.21f},{"osc2fine",4},
    {"cut1",1630},{"env1",.82f},{"glide",187},{"ampA",21},{"ampR",294},{"lfoRate",5.5f},
    {"lfoPitch",.064f},{"fx2on",1},{"fx2time",318},{"fx2mix",.18f},{"fx3on",1},{"fx3mix",.14f}});
patch(ArcBank::Mono,"Acid Line","303   /   Resonant bass","mono tb-303 tb303 303 roland acid bass sequence squelch",mono,-13,{
    {"osc1level",.87f},{"cut1",446},{"env1",3.45f},{"res1",.71f},{"key1",.28f},
    {"ampA",1},{"ampD",377},{"ampS",.38f},{"ampR",67},{"modA",1},{"modD",272},{"modS",0},
    {"glide",41},{"fx0on",1},{"fx0drive",8},{"fx0mix",.38f},{"fx0tone",.12f}});
patch(ArcBank::Mono,"Pulse Runner","SH-101   /   Sub bass","mono sh-101 sh101 roland square pulse sub bass sequence",mono,-9,{
    {"osc1wave",1},{"osc1width",.34f},{"osc1level",.53f},{"subwave",2},{"sublevel",.34f},
    {"cut1",367},{"env1",2.81f},{"res1",.34f},{"ampD",304},{"ampS",.48f},{"ampR",60},
    {"modD",191},{"modS",.02f},{"glide",19},{"lfoRate",.66f},{"lfoWidth",.12f}});
patch(ArcBank::Mono,"Voltage Bite","MS-20   /   Dual filter","mono korg ms-20 ms20 lead grit distorted bass",mono,-16,{
    {"osc1wave",1},{"osc1width",.21f},{"osc2wave",0},{"osc2semi",7},{"osc2level",.33f},
    {"type1",1},{"type2",2},{"cut1",652},{"res1",.61f},{"cut2",168},{"res2",.59f},{"env2",1.41f},
    {"env1",2.66f},{"drive1",9},{"drive2",5},{"modD",470},{"modS",.16f},{"ampR",125},
    {"fx0on",1},{"fx0drive",11},{"fx0mix",.48f},{"fx0tone",.21f}});
patch(ArcBank::Mono,"Westbound","Mini   /   Whistle lead","mono moog minimoog west-coast funk whistle lead glide",mono,-9,{
    {"osc1wave",3},{"osc1level",.67f},{"osc2wave",0},{"osc2level",.11f},{"glide",234},
    {"cut1",2200},{"env1",.57f},{"res1",.29f},{"drive1",0},{"ampA",12},{"ampS",.95f},
    {"lfoRate",5.7f},{"lfoPitch",.093f},{"fx2on",1},{"fx2time",183},{"fx2mix",.15f}});
patch(ArcBank::Mono,"Pedal Steel","Taurus   /   Pedal bass","mono moog taurus pedal bass sub drone deep",mono,-15,{
    {"osc2wave",0},{"osc2fine",7},{"osc2level",.61f},{"sublevel",.41f},{"ampA",84},{"ampS",.98f},
    {"ampR",620},{"modA",315},{"modD",1810},{"modS",.24f},{"cut1",146},{"key1",.21f},
    {"res1",.25f},{"env1",2.52f},{"glide",94},{"drive1",8}});
patch(ArcBank::Mono,"Odyssey","ARP   /   Octave solo","mono arp odyssey saw octave lead solo echo",mono,-8,{
    {"osc2wave",1},{"osc2width",.24f},{"osc2level",.32f},{"osc2semi",12},{"osc2fine",-5},
    {"cut1",1250},{"res1",.33f},{"env1",1.66f},{"ampA",14},{"ampR",210},{"modA",52},
    {"modD",742},{"modS",.28f},{"lfoRate",5.1f},{"lfoWidth",.088f},{"lfoPitch",.04f},
    {"fx2on",1},{"fx2time",364},{"fx2mix",.24f},{"fx2feedback",.33f},{"fx3on",1}});
