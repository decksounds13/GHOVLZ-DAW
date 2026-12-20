// The 808s play at concert pitch. Keep a phase-stable fundamental, no stereo
// effects, and an independent attack sweep so a held slide doesn't hit twice.
const auto sub808=derive(dry,{
    {"osc1wave",3},{"osc1level",.93f},{"osc2wave",3},{"osc2semi",12},
    {"mode",1},{"legato",1},{"glide",102},{"pitchEnv",29},{"pitchTime",74},{"pitchCurve",-.9f},
    {"type1",1},{"cut1",580},{"key1",.32f},{"res1",.1f},{"env1",1.9f},
    {"modA",.5f},{"modD",125},{"modS",0},{"modR",110},
    {"ampA",.66f},{"ampD",3130},{"ampS",.1f},{"ampR",245},{"ampRCurve",-.39f},{"velocity",.46f}
});
patch(ArcBank::EightOhEight,"Foundation 808","Trap   /   Clean sub","808 808s trap hip-hop hiphop sub bass clean deep sine",sub808,-11,{
    {"osc2level",.045f},{"pitchEnv",25},{"pitchTime",66},{"ampD",4340},{"ampS",.18f},{"ampR",375}});
patch(ArcBank::EightOhEight,"Spinz Tail","Trap   /   Long sustain","808 808s spinz hip-hop hiphop trap bass sub long sustain",sub808,-14,{
    {"osc2level",.094f},{"osc3semi",19},{"osc3level",.038f},{"pitchEnv",32},{"pitchTime",87},
    {"ampD",5380},{"ampS",.22f},{"ampR",680},{"ampRCurve",-.22f},{"glide",131},
    {"fx0on",1},{"fx0drive",6},{"fx0mix",.33f},{"fx0tone",-.25f}});
patch(ArcBank::EightOhEight,"Short Zay","Trap   /   Tight punch","808 808s zay trap hip-hop hiphop punch short bass clipped",sub808,-13,{
    {"pitchEnv",37},{"pitchTime",57},{"pitchCurve",-.65f},{"ampD",920},{"ampS",.018f},
    {"ampR",88},{"glide",48},{"cut1",1100},{"osc2level",.11f},{"fx0on",1},{"fx0drive",10},
    {"fx0mix",.71f},{"fx0tone",.21f}});
patch(ArcBank::EightOhEight,"South Slide","Drill   /   Long glide","808 808s drill uk ukdrill slide glide bass portamento",sub808,-16,{
    {"glide",284},{"ampD",3970},{"ampS",.49f},{"ampR",119},{"pitchEnv",22},{"pitchTime",104},
    {"osc2level",.13f},{"osc3semi",19},{"osc3level",.036f},{"drive1",4},{"cut1",940},
    {"fx0on",1},{"fx0drive",7},{"fx0mix",.47f}});
patch(ArcBank::EightOhEight,"Redline 808","Rage   /   Clipped","808 808s rage trap clipped distorted hard bass saturation",sub808,-20,{
    {"osc2wave",2},{"osc2level",.17f},{"pitchEnv",34},{"pitchTime",45},{"ampD",2700},
    {"ampS",.25f},{"ampR",156},{"glide",74},{"fx0on",1},{"fx0routing",1},{"fx0drive",7},
    {"fx0s1shape",0},{"fx0s1drive",8},{"fx0s2shape",1},{"fx0s2drive",5},{"fx0s2cut",3700},
    {"fx0s3on",0},{"fx0mix",.63f}});
patch(ArcBank::EightOhEight,"Dust Cone","Phonk   /   Mid grit","808 808s phonk cowbell drift trap bass crunch distorted",sub808,-18,{
    {"osc2wave",0},{"osc2level",.21f},{"osc2semi",0},{"pitchEnv",17},{"pitchTime",123},
    {"ampD",1920},{"ampS",.23f},{"ampR",136},{"cut1",750},{"drive1",6},{"fx0on",1},
    {"fx0routing",3},{"fx0lowSplit",115},{"fx0highSplit",1700},{"fx0s1on",0},
    {"fx0s2drive",20},{"fx0s2shape",2},{"fx0s3shape",4},{"fx0mix",.66f},{"fx0drive",3}});
patch(ArcBank::EightOhEight,"Ghost Note","R&B   /   Soft attack","808 808s rnb r&b soul alt bass sub soft warm",sub808,-11,{
    {"osc2level",.025f},{"ampA",13},{"pitchEnv",5},{"pitchTime",153},{"cut1",230},{"ampD",4950},
    {"ampS",.29f},{"ampR",401},{"glide",185},{"velocity",.77f},{"drive1",2}});
patch(ArcBank::EightOhEight,"Kickback","Bounce   /   Kick tail","808 808s kick bass drum bounce trap short tuned",sub808,-11,{
    {"legato",0},{"glide",0},{"pitchEnv",46},{"pitchTime",111},{"pitchCurve",-.78f},
    {"ampA",.5f},{"ampD",631},{"ampS",0},{"ampR",115},{"ampDCurve",.17f},{"cut1",383},
    {"env1",4.7f},{"modD",39},{"osc2level",.065f},{"fx0on",1},{"fx0drive",9},{"fx0mix",.39f}});

// Use both a downward scoop and an upward pitch gesture. The chord stabs
// carry their own intervals, so one MIDI note is enough.
const auto rave=derive(dry,{
    {"osc1level",.63f},{"osc2wave",0},{"osc2level",.5f},{"osc2fine",-9},{"osc1fine",7},
    {"osc1pan",-.22f},{"osc2pan",.22f},{"type1",1},{"cut1",2650},{"env1",1.86f},
    {"key1",.4f},{"modA",3},{"modD",540},{"modS",.26f},{"type2",2},{"cut2",116},
    {"ampA",3},{"ampD",850},{"ampS",.71f},{"ampR",230},{"unison",2},{"detune",14},
    {"spread",.74f},{"fx3on",1},{"fx3size",.73f},{"fx3mix",.18f}
});
patch(ArcBank::Rave,"Hoover Lift","Hardcore   /   Rising PWM","rave hoover hardcore gabber pwm lead hardstyle rise detuned",rave,-7,{
    {"osc1wave",1},{"osc1width",.34f},{"osc2wave",1},{"osc2semi",12},{"osc2width",.43f},
    {"osc3wave",0},{"osc3semi",-12},{"osc3level",.33f},{"sublevel",.09f},{"detune",23},
    {"lfoRate",1.88f},{"lfoWidth",.22f},{"pitchEnv",-13},{"pitchTime",345},{"pitchCurve",-.21f},
    {"ampA",12},{"ampR",424},{"cut1",3100},{"cut2",145},{"fx1on",1},{"fx1style",1},
    {"fx1depth",.88f},{"fx1rate",1.51f},{"fx1mix",.31f},{"fx0on",1},{"fx0drive",7},{"fx0mix",.26f}});
patch(ArcBank::Rave,"Warehouse Hit","Rave   /   Minor stab","rave warehouse stab minor chord hardcore old-school oldschool house",rave,-6,{
    {"osc2semi",3},{"osc2level",.47f},{"osc3wave",0},{"osc3semi",7},{"osc3level",.41f},
    {"unison",1},{"detune",5},{"cut1",923},{"env1",3.52f},{"res1",.32f},
    {"modD",234},{"modS",0},{"ampD",451},{"ampS",.035f},{"ampR",145},{"pitchEnv",1.65f},
    {"pitchTime",62},{"pitchCurve",-.46f},{"fx0on",1},{"fx0drive",5},{"fx0mix",.27f},{"fx3mix",.24f}});
patch(ArcBank::Rave,"Laser Choir","Trance   /   Supersaw","rave trance supersaw super saw edm festival lead big-room anthem",rave,-6,{
    {"osc3wave",0},{"osc3semi",0},{"osc3fine",2},{"osc3level",.48f},{"detune",18.7f},
    {"spread",.95f},{"cut1",4350},{"ampA",9},{"ampS",.91f},{"ampR",530},
    {"fx2on",1},{"fx2time",321},{"fx2feedback",.38f},{"fx2mix",.23f},{"fx3mix",.28f}});
patch(ArcBank::Rave,"Hard Donk","Bounce   /   FM knock","rave donk bounce hard-house hardhouse fm pluck bass knock",rave,-7,{
    {"osc1wave",3},{"osc1fine",0},{"osc1pan",0},{"osc1level",.94f},{"osc2wave",3},{"osc2semi",24},
    {"osc2level",0},{"osc2fine",0},{"fm21",3.5f},{"fmEnv",1},{"type2",0},{"cut1",465},{"env1",3.8f},
    {"modD",150},{"modS",0},{"unison",0},{"ampD",412},{"ampS",.045f},{"ampR",96},
    {"pitchEnv",14},{"pitchTime",43},{"pitchCurve",-.71f},{"fx3mix",.09f}});
patch(ArcBank::Rave,"Panic Siren","Hardstyle   /   Down sweep","rave siren screech hardstyle hardcore lead pitch sweep",rave,-11,{
    {"osc2wave",1},{"osc2width",.21f},{"osc2semi",7},{"unison",1},{"detune",11},
    {"type1",3},{"cut1",1400},{"res1",.68f},{"key1",.69f},{"env1",1.8f},{"modD",840},
    {"pitchEnv",17},{"pitchTime",585},{"pitchCurve",.32f},{"lfoRate",6.7f},{"lfoPitch",.38f},
    {"fx0on",1},{"fx0drive",12},{"fx0mix",.47f},{"fx2on",1},{"fx2time",202},{"fx2mix",.22f}});
patch(ArcBank::Rave,"Euro Stack","Eurodance   /   Octaves","rave eurodance euro dance dancecore lead octave trance hands-up",rave,-5,{
    {"osc2wave",1},{"osc2width",.31f},{"osc2level",.37f},{"osc3wave",0},{"osc3level",.4f},
    {"osc3semi",12},{"pitchEnv",-2},{"pitchTime",63},{"ampA",4},{"ampR",162},
    {"lfoWidth",.12f},{"lfoRate",.65f},{"fx2on",1},{"fx2time",214},{"fx2mix",.19f}});
patch(ArcBank::Rave,"Squid 303","Acid   /   Resonant mono","rave acid 303 tb-303 hard techno bass psytrance squelch",dry,-18,{
    {"osc1wave",1},{"osc1width",.42f},{"mode",1},{"legato",1},{"glide",74},{"cut1",513},{"res1",.72f},
    {"key1",.24f},{"env1",3.61f},{"modA",.5f},{"modD",365},{"modS",.04f},{"ampA",1},{"ampR",64},
    {"ampS",.5f},{"fx0on",1},{"fx0drive",11},{"fx0mix",.56f},{"fx2on",1},{"fx2time",159},{"fx2mix",.15f}});
patch(ArcBank::Rave,"Flashbulb","Hard trance   /   Gate","rave trance gate gated pulse saw rhythmic chords edm",rave,-5,{
    {"osc2semi",12},{"osc2level",.28f},{"osc3wave",0},{"osc3semi",0},{"osc3level",.4f},
    {"ampA",9},{"ampR",327},{"lfoWave",0},{"lfoRate",9.33333f},{"lfoAmp",.9f},
    {"lfoCut",.64f},{"cut1",1680},{"detune",16},{"fx2on",1},{"fx2time",321},{"fx2mix",.16f}});

// Bass music. Keep the sub centred. Phase movement comes from oscillator
// beating, FM, animated filters and drive, with no wash on the bottom end.
const auto heavy=derive(dry,{
    {"mode",1},{"legato",1},{"glide",58},{"osc1level",.64f},{"osc2wave",0},
    {"osc2level",.54f},{"osc1fine",-13},{"osc2fine",13},{"sublevel",.18f},
    {"cut1",770},{"res1",.32f},{"env1",1.5f},{"key1",.29f},{"modD",510},
    {"ampA",4},{"ampS",.83f},{"ampR",113},{"fx0on",1},{"fx0drive",6},{"fx0mix",.37f}
});
patch(ArcBank::Bass,"Underpass","D&B   /   Reese","dnb drum and bass drum-and-bass d&b reese jungle detuned roller",heavy,-13,{
    {"osc1fine",-22},{"osc2fine",22},{"osc1pan",-.23f},{"osc2pan",.23f},
    {"osc3wave",0},{"osc3level",.23f},{"osc3semi",12},{"osc3fine",-5},
    {"type1",1},{"cut1",1430},{"type2",4},{"cut2",625},{"res2",.56f},
    {"lfoRate",.37f},{"lfoCut",.96f},{"env1",.67f},{"glide",116},{"ampR",191}});
patch(ArcBank::Bass,"Depth Charge","Dubstep   /   Wobble","dubstep wobble wub lfo uk 140 bass",heavy,-15,{
    {"osc2wave",1},{"osc2width",.32f},{"osc2semi",12},{"osc1fine",0},{"osc2fine",0},
    {"lfoRate",4.66667f},{"lfoCut",2.67f},{"lfoWidth",.12f},{"cut1",670},{"env1",.31f},
    {"res1",.52f},{"key1",.17f},{"fx0drive",9},{"fx0mix",.46f}});
patch(ArcBank::Bass,"Gargoyle","Neuro   /   FM growl","dnb neuro neurofunk dubstep growl fm formant bass",heavy,-11,{
    {"osc1wave",3},{"osc1fine",0},{"osc1level",.87f},{"osc2wave",3},{"osc2level",0},{"osc2semi",19},
    {"osc2fine",2},{"fm21",3.81f},{"fm32",1.85f},{"fmEnv",.94f},{"type1",3},{"cut1",412},
    {"res1",.73f},{"type2",1},{"cut2",1450},{"res2",.43f},{"rout",1},{"env1",2.44f},
    {"env2",-1.04f},{"modA",89},{"modD",712},{"lfoWave",1},{"lfoCut",.81f},{"lfoRate",2.2f},
    {"fx0routing",1},{"fx0s1shape",3},{"fx0s1drive",7},{"fx0s2shape",0},{"fx0s3on",0}});
patch(ArcBank::Bass,"Speed Dial","UKG   /   FM pluck","ukg uk garage uk-garage speed-garage bass pluck organ fm",heavy,-8,{
    {"osc1wave",3},{"osc1fine",0},{"osc1level",.82f},{"osc2wave",3},{"osc2level",.13f},
    {"osc2semi",19},{"osc2fine",0},{"sublevel",.08f},{"fm21",1.45f},{"fmEnv",.89f},
    {"cut1",425},{"env1",3.31f},{"res1",.23f},{"modD",219},{"ampD",624},{"ampS",.12f},
    {"ampR",138},{"pitchEnv",5.3f},{"pitchTime",32},{"fx0mix",.16f}});
patch(ArcBank::Bass,"Gridlock","Riddim   /   Metallic","riddim dubstep robotic metallic tearout bass fm",heavy,-12,{
    {"osc1wave",2},{"osc1fine",0},{"osc2wave",3},{"osc2semi",25},{"osc2fine",-16},{"osc2level",.1f},
    {"fm21",4.66f},{"fm31",.76f},{"fm32",.39f},{"fmEnv",.64f},{"type1",1},{"cut1",1490},
    {"type2",4},{"cut2",876},{"res2",.47f},{"env2",-1.34f},{"lfoCut",1.18f},{"lfoRate",2.33f},
    {"fx0drive",12},{"fx0mix",.48f},{"fx2on",1},{"fx2time",14},{"fx2feedback",.55f},{"fx2mix",.22f}});
patch(ArcBank::Bass,"Jump Start","Jump up   /   Bark","dnb drum and bass jump-up jumpup foghorn distorted stab",heavy,-20,{
    {"osc1wave",1},{"osc1width",.3f},{"osc2semi",12},{"osc1fine",0},{"osc2fine",-6},
    {"pitchEnv",-6},{"pitchTime",99},{"pitchCurve",-.24f},{"cut1",1170},{"env1",2.31f},
    {"res1",.52f},{"modA",36},{"modD",350},{"modS",.06f},{"fx0drive",11},{"fx0mix",.55f}});
patch(ArcBank::Bass,"Low Tide","Liquid   /   Sine sub","liquid dnb drum and bass sub clean jungle sine deep",heavy,-12,{
    {"osc1wave",3},{"osc1fine",0},{"osc1level",.94f},{"osc2wave",2},{"osc2fine",6},{"osc2level",.125f},
    {"sublevel",0},{"type1",1},{"cut1",296},{"env1",.81f},{"ampA",18},{"ampR",219},
    {"glide",136},{"fx0on",0},{"lfoRate",.31f},{"lfoAmp",.084f}});
patch(ArcBank::Bass,"Sidewinder","Bass house   /   Yoi","bass-house electro house bass yoi growl dubstep",heavy,-12,{
    {"osc2semi",12},{"osc2level",.33f},{"osc2wave",1},{"osc2width",.29f},{"type1",3},{"type2",1},
    {"rout",1},{"cut1",407},{"res1",.74f},{"env1",2.76f},{"cut2",723},{"res2",.3f},{"env2",-.9f},
    {"modA",65},{"modD",557},{"modS",.05f},{"fx0routing",2},{"fx0s2shape",3},{"fx0mix",.58f}});

// Club parts: short, note-driven envelopes for offbeats and syncopation.
const auto club=derive(dry,{
    {"osc1level",.69f},{"osc2wave",0},{"osc2level",.32f},{"osc2fine",6},
    {"ampA",2},{"ampD",510},{"ampS",.085f},{"ampR",164},{"cut1",544},{"res1",.36f},
    {"env1",3.45f},{"modA",2},{"modD",298},{"modS",.02f}
});
patch(ArcBank::Club,"Back Room","Tech house   /   Pluck","club tech-house house groovy tech bass pluck offbeat",club,-8,{
    {"osc1wave",1},{"osc1width",.33f},{"sublevel",.17f},{"mode",1},{"cut1",319},
    {"res1",.41f},{"ampR",76},{"modD",218},{"drive1",5},{"pitchEnv",9},{"pitchTime",36}});
patch(ArcBank::Club,"Tunnel Rat","Techno   /   Rumble","club techno industrial hard rumble bass kick dark",club,-13,{
    {"osc1wave",3},{"osc2wave",2},{"osc2semi",12},{"osc2level",.17f},{"mode",1},{"pitchEnv",27},
    {"pitchTime",197},{"pitchCurve",-.94f},{"cut1",260},{"env1",2.44f},{"ampD",1380},{"ampR",520},
    {"fx0on",1},{"fx0drive",13},{"fx0mix",.5f},{"fx3on",1},{"fx3mix",.3f},{"fx3damp",.79f}});
patch(ArcBank::Club,"Tension","Melodic techno   /   Pluck","club melodic techno progressive pluck arp sequence delay",club,-7,{
    {"osc2semi",12},{"osc3wave",0},{"osc3semi",0},{"osc3fine",-8},{"osc3level",.25f},{"cut1",468},
    {"ampD",911},{"ampR",465},{"modD",465},{"lfoCut",.43f},{"lfoRate",.17f},{"fx2on",1},
    {"fx2time",357},{"fx2feedback",.53f},{"fx2mix",.32f},{"fx3on",1},{"fx3mix",.21f}});
patch(ArcBank::Club,"Deep End","Deep house   /   Chord","club deep-house deep house chord stab minor seventh",club,-8,{
    {"osc1wave",2},{"osc2wave",1},{"osc2semi",3},{"osc2level",.35f},{"osc3wave",0},{"osc3semi",10},
    {"osc3level",.29f},{"cut1",859},{"ampA",11},{"ampD",1290},{"ampS",.21f},{"ampR",480},
    {"modD",638},{"env1",1.83f},{"fx1on",1},{"fx1style",1},{"fx1mix",.27f},{"fx3on",1}});
patch(ArcBank::Club,"Flame Keys","Piano house   /   Keys","club piano-house piano house organ keys italo",club,-10,{
    {"osc1wave",3},{"osc2wave",3},{"osc2semi",12},{"osc2level",.22f},{"osc3semi",19},{"osc3level",.14f},
    {"fm21",.73f},{"fm31",.65f},{"fmEnv",.85f},{"cut1",1890},{"type1",1},{"modD",275},
    {"ampD",1740},{"ampS",.25f},{"ampR",276},{"velocity",.84f},{"fx3on",1},{"fx3mix",.2f}});
patch(ArcBank::Club,"Orbit Log","Amapiano   /   Log drum","club amapiano afro-house afrobeats log drum bass fm",club,-9,{
    {"osc1wave",3},{"osc1level",.95f},{"osc2wave",3},{"osc2semi",19},{"osc2fine",-3},{"osc2level",0},
    {"fm21",1.75f},{"fmEnv",1},{"pitchEnv",19},{"pitchTime",121},{"pitchCurve",-.66f},
    {"modD",179},{"cut1",245},{"env1",3.85f},{"ampD",1310},{"ampR",275},{"mode",1},{"glide",35}});
patch(ArcBank::Club,"Off Grid","Psytrance   /   Roller","club psytrance psy trance bass offbeat rolling goa",club,-6,{
    {"osc1level",.88f},{"osc2level",0},{"mode",1},{"modA",.85f},{"modD",138},{"modS",.02f},
    {"cut1",321},{"res1",.27f},{"ampD",357},{"ampS",.24f},{"ampR",32},{"pitchEnv",3.4f},{"pitchTime",20}});
patch(ArcBank::Club,"Ascension","Progressive   /   Pluck","club progressive house trance arp pluck edm festival",rave,-5,{
    {"ampD",691},{"ampR",410},{"ampS",.063f},{"modD",408},{"modS",0},{"cut1",697},{"type1",5},
    {"env1",4.1f},{"res1",.28f},{"fx2on",1},{"fx2time",352},{"fx2mix",.24f},{"fx3mix",.29f}});

// Trap melodies, pop keys and synthetic textures that leave room for a vocal.
const auto soft=derive(dry,{
    {"type1",1},{"cut1",1460},{"env1",1.72f},{"modD",466},{"ampA",6},{"ampD",1610},
    {"ampS",.17f},{"ampR",653},{"velocity",.78f},{"fx1on",1},{"fx1style",1},
    {"fx1rate",.33f},{"fx1depth",.46f},{"fx1mix",.27f},{"fx3on",1},{"fx3size",.82f},{"fx3mix",.23f}
});
patch(ArcBank::Pop,"Ice Chain","Trap   /   Glass bell","pop trap bell pluck music-box chime drill melody hip-hop",soft,-7,{
    {"osc1wave",3},{"osc2wave",3},{"osc2semi",31},{"osc2fine",12},{"osc3semi",25},{"osc3fine",-31},
    {"fm21",2.16f},{"fm31",.74f},{"fmEnv",.97f},{"ampA",.7f},{"ampD",1960},{"ampS",.024f},
    {"cut1",2350},{"modD",355},{"modS",0},{"fx2on",1},{"fx2time",321},{"fx2feedback",.41f}});
patch(ArcBank::Pop,"Glass Jaw","Rage   /   Square lead","pop rage trap hyperpop lead square videogame slide",rave,-10,{
    {"mode",1},{"legato",1},{"glide",85},{"osc1wave",1},{"osc1width",.47f},{"osc2wave",1},
    {"osc2semi",12},{"osc2width",.33f},{"osc2level",.29f},{"unison",1},{"detune",7},{"lfoWidth",.13f},
    {"lfoRate",.59f},{"pitchEnv",-5.5f},{"pitchTime",70},{"fx0on",1},{"fx0drive",5},{"fx0mix",.32f}});
patch(ArcBank::Pop,"Bit Crush","Hyperpop   /   Laser","pop hyperpop glitch digicore lead fm laser pitch",soft,-7,{
    {"osc1wave",1},{"osc1width",.17f},{"osc2wave",3},{"osc2semi",19},{"fm21",.53f},{"fmEnv",1},
    {"pitchEnv",12},{"pitchTime",126},{"pitchCurve",-.83f},{"cut1",4200},{"ampA",1},{"ampD",563},
    {"ampS",.39f},{"ampR",173},{"fx0on",1},{"fx0routing",1},{"fx0s1shape",3},{"fx0s1drive",8},
    {"fx0s2on",0},{"fx0s3on",0},{"fx0mix",.28f},{"fx2on",1},{"fx2time",154},{"fx2mix",.2f}});
patch(ArcBank::Pop,"Satin Room","Alt R&B   /   Keys","pop rnb r&b alt neo-soul neo soul keys chords soft",soft,-9,{
    {"osc1wave",3},{"osc2wave",2},{"osc2level",.16f},{"osc2fine",6},{"osc3semi",12},
    {"osc3level",.08f},{"fm31",.3f},{"fmEnv",.74f},{"ampA",22},{"ampD",3320},{"ampS",.32f},
    {"cut1",887},{"modD",555},{"lfoRate",3.76f},{"lfoAmp",.23f},{"fx1mix",.35f}});
patch(ArcBank::Pop,"Cassette Air","Lo-fi   /   Dusty pad","pop lofi lo-fi chill chillhop pad tape noise hip-hop",soft,-7,{
    {"osc1wave",2},{"osc2wave",0},{"osc2fine",-7},{"osc2level",.21f},{"noise",.056f},
    {"ampA",273},{"ampD",2920},{"ampS",.76f},{"ampR",1880},{"type1",5},{"cut1",996},
    {"type2",2},{"cut2",172},{"env1",.73f},{"modA",496},{"lfoRate",.49f},{"lfoPitch",.18f},
    {"lfoCut",.25f},{"fx1depth",.76f},{"fx3mix",.34f}});
patch(ArcBank::Pop,"Air Gap","Future bass   /   Pump","pop future-bass future bass saw chords pump edm",rave,-4,{
    {"osc3wave",0},{"osc3level",.31f},{"osc3semi",12},{"ampA",122},{"ampACurve",.31f},{"ampR",212},
    {"cut1",1660},{"modA",164},{"modS",.35f},{"lfoRate",2.33333f},{"lfoAmp",.7f},{"lfoCut",.91f},
    {"detune",21},{"fx1on",1},{"fx1style",1},{"fx1mix",.17f}});
patch(ArcBank::Pop,"Silver Lining","Synth pop   /   Pluck","pop synthpop synth-pop dance-pop keys pluck bright",soft,-8,{
    {"osc1wave",1},{"osc1width",.28f},{"osc2wave",0},{"osc2level",.18f},{"osc2semi",12},
    {"osc2fine",-9},{"type1",5},{"cut1",670},{"env1",3.33f},{"ampA",3},{"ampD",968},{"ampS",.14f},
    {"ampR",279},{"lfoRate",.47f},{"lfoWidth",.105f},{"fx2on",1},{"fx2time",227},{"fx2mix",.19f}});
patch(ArcBank::Pop,"Blue Hour","Ambient   /   Vocal pad","pop ambient atmospheric vocal choir pad cinematic texture",soft,-6,{
    {"osc1wave",2},{"osc2wave",0},{"osc2fine",9},{"osc2level",.43f},{"osc3wave",0},{"osc3semi",12},
    {"osc3level",.25f},{"type1",3},{"type2",3},{"rout",1},{"cut1",517},{"cut2",1560},
    {"res1",.68f},{"res2",.75f},{"key1",.2f},{"env1",.9f},{"env2",-.5f},{"noise",.018f},
    {"ampA",472},{"ampS",.74f},{"ampR",2100},{"modA",823},{"modD",2100},{"modS",.3f},
    {"lfoRate",.225f},{"lfoPitch",.047f},{"fx3size",.91f},{"fx3mix",.36f}});
