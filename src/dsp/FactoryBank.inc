// Track utilities and analysis. Analyzer gain affects the audio path.
add("utility", "Trim -6 dB", {{"gain",-6.f},{"width",1.f},{"mono",0.f}});
add("utility", "Mono Check", {{"gain",0.f},{"width",1.f},{"mono",1.f}});
add("utility", "Narrow 60%", {{"gain",0.f},{"width",.6f},{"mono",0.f}});
add("utility", "Wide 130%", {{"gain",-2.5f},{"width",1.3f},{"mono",0.f}});
add("analyzer", "Audio Trim -3 dB", {{"gain",-3.f}});
add("tuner", "Quiet DI", {{"floor",-76.f}});
add("tuner", "Stage mute", {{"mute",1.f},{"floor",-55.f}});
add("tuner", "A = 432 Hz", {{"reference",432.f}});
add("tuner", "A = 442 Hz", {{"reference",442.f}});
add("analyzer", "Audio Trim -12 dB", {{"gain",-12.f}});

// EQ Eight uses the default band types and starts with bands 3 and 7 enabled.
add("eq", "Vocal Clarity", {
    {"on1",1.f},{"freq1",85.f},{"freq3",310.f},{"gain3",-2.5f},{"q3",1.1f},
    {"on5",1.f},{"freq5",3200.f},{"gain5",1.8f},{"q5",.9f},{"freq7",10400.f},{"gain7",1.5f}});
add("eq", "Kick Definition", {
    {"on1",1.f},{"freq1",27.f},{"on2",1.f},{"freq2",80.f},{"gain2",2.f},
    {"freq3",380.f},{"gain3",-3.5f},{"q3",1.3f},{"on5",1.f},{"freq5",3700.f},{"gain5",2.f},{"on7",0.f}});
add("eq", "Soft Top", {
    {"on3",0.f},{"on6",1.f},{"freq6",4900.f},{"gain6",-1.7f},{"q6",1.3f},
    {"freq7",8500.f},{"gain7",-2.8f}});
add("eq", "Radio Band", {
    {"on1",1.f},{"freq1",380.f},{"q1",.9f},{"freq3",1500.f},{"gain3",3.f},
    {"q3",1.2f},{"on7",0.f},{"on8",1.f},{"freq8",3400.f},{"q8",.9f}});

add("compressor", "Bus Glue", {
    {"threshold",-16.f},{"ratio",2.f},{"attack",30.f},{"release",160.f},{"knee",9.f},{"makeup",1.f},{"mix",.9f}});
add("compressor", "Vocal Leveler", {
    {"threshold",-23.f},{"ratio",3.f},{"attack",7.f},{"release",90.f},{"knee",10.f},{"makeup",3.f},{"mix",1.f}});
add("compressor", "Parallel Drums", {
    {"threshold",-28.f},{"ratio",8.f},{"attack",3.f},{"release",65.f},{"knee",3.f},{"makeup",7.f},{"mix",.35f}});
add("limiter", "Peak Catch -1 dB", {{"ceiling",-1.f},{"lookahead",0.f},{"release",95.f}});
add("limiter", "Fast Drums", {{"ceiling",-2.f},{"lookahead",0.f},{"release",42.f}});
add("limiter", "Bass Control", {{"ceiling",-4.f},{"lookahead",0.f},{"release",190.f}});
add("gate", "Quiet Pauses", {{"threshold",-48.f},{"attack",2.f},{"release",165.f},{"range",-15.f}});
add("gate", "Snare Bleed", {{"threshold",-30.f},{"attack",.2f},{"release",85.f},{"range",-28.f}});
add("gate", "Short Chops", {{"threshold",-24.f},{"attack",.5f},{"release",30.f},{"range",-70.f}});

add("saturator", "Warm Bus", {{"drive",3.f},{"tone",.18f},{"mix",.4f},{"output",-1.8f}});
add("saturator", "Bass Harmonics", {{"drive",10.f},{"tone",-.16f},{"mix",.35f},{"output",-4.f}});
add("saturator", "Drum Crunch", {{"drive",16.f},{"tone",.12f},{"mix",.32f},{"output",-5.f}});
add("saturator", "Dark Fuzz", {{"drive",27.f},{"tone",.64f},{"mix",.9f},{"output",-10.f}});
add("saturator", "Valve Stack", {
    {"routing",1},{"drive",2},{"s1shape",2},{"s1drive",5},{"s1bias",.18f},{"s1level",-5},
    {"s2shape",0},{"s2drive",4},{"s2cut",10500},{"s2level",-4},
    {"s3shape",4},{"s3drive",1},{"s3level",-2},{"mix",.62f},{"output",-3}});
add("saturator", "Crushed Drums", {
    {"routing",2},{"drive",6},{"s1shape",1},{"s1drive",12},{"s1cut",8400},{"s1level",-6},
    {"s2shape",2},{"s2drive",3},{"s2bias",-.15f},{"s3shape",4},{"s3drive",5},
    {"mix",.38f},{"output",-3}});
add("saturator", "Split Bass", {
    {"routing",3},{"drive",2},{"lowSplit",135},{"highSplit",1800},{"s1on",0},
    {"s2shape",2},{"s2drive",10},{"s2level",-5},{"s3shape",0},{"s3drive",5},{"s3cut",7200},
    {"mix",.6f},{"output",-3}});
add("saturator", "Side Sparkle", {
    {"routing",4},{"drive",1},{"s1on",0},{"s2shape",2},{"s2drive",5},{"s2bias",.08f},
    {"s2cut",15400},{"s2level",-3},{"s3on",0},{"mix",.5f},{"output",-1}});
add("saturator", "Folded Lead", {
    {"routing",1},{"drive",4},{"s1shape",3},{"s1drive",8},{"s1bias",.1f},{"s1level",-6},
    {"s2shape",5},{"s2drive",5},{"s2cut",6800},{"s3shape",2},{"s3drive",3},{"s3cut",8800},
    {"tone",.19f},{"mix",.65f},{"output",-4}});
add("saturator", "Three Band Heat", {
    {"routing",3},{"drive",1},{"lowSplit",210},{"highSplit",4400},{"s1shape",0},{"s1drive",2},
    {"s2shape",2},{"s2drive",4},{"s2level",-4},{"s3shape",4},{"s3drive",2},{"s3level",-6},
    {"mix",.34f},{"output",-2}});
add("filter", "Cut Rumble", {{"type",1.f},{"cutoff",45.f},{"reso",.71f},{"drive",0.f},{"mix",1.f}});
add("filter", "Muffled Piano", {{"type",0.f},{"cutoff",1550.f},{"reso",.85f},{"drive",1.5f},{"mix",.94f}});
add("filter", "Nasal Sweep", {{"type",2.f},{"cutoff",1180.f},{"reso",2.8f},{"drive",4.f},{"mix",.72f}});

// Delay times are in milliseconds.
add("delay", "Slapback", {{"timeMs",95.f},{"feedback",.08f},{"mix",.17f},{"sync",0.f}});
add("delay", "Vocal Repeat", {{"timeMs",285.f},{"feedback",.28f},{"mix",.2f},{"sync",0.f}});
add("delay", "Long Trails", {{"timeMs",625.f},{"feedback",.58f},{"mix",.24f},{"sync",0.f}});
add("delay", "Echo Send", {{"timeMs",375.f},{"feedback",.4f},{"mix",1.f},{"sync",0.f}});
add("reverb", "Small Room", {{"size",.24f},{"damp",.52f},{"mix",.13f}});
add("reverb", "Bright Chamber", {{"size",.57f},{"damp",.18f},{"mix",.2f}});
add("reverb", "Dark Hall", {{"size",.9f},{"damp",.68f},{"mix",.32f}});
add("reverb", "Hall Send", {{"size",.82f},{"damp",.42f},{"mix",1.f}});
add("chorus", "Light Double", {{"rate",.32f},{"depth",.22f},{"mix",.24f}});
add("chorus", "Slow Ensemble", {{"rate",.19f},{"depth",.78f},{"mix",.42f}});
add("chorus", "Tape Flutter", {{"rate",3.4f},{"depth",.075f},{"mix",.53f}});
add("flanger", "Soft Comb", {{"rate",.24f},{"depth",.24f},{"feedback",.14f},{"mix",.27f}});
add("flanger", "Jet Sweep", {{"rate",.1f},{"depth",.95f},{"feedback",.57f},{"mix",.43f}});
add("phaser", "Slow Drift", {{"rate",.13f},{"depth",.88f},{"mix",.34f}});
add("phaser", "Funk Keys", {{"rate",1.45f},{"depth",.61f},{"mix",.49f}});

// Instrument envelopes use seconds.
add("wavetable", "Round Bass", {
    {"position",0.f},{"wave",.08f},{"unison",1.f},{"cutoff",650.f},{"resonance",.74f},
    {"attack",.004f},{"decay",.15f},{"sustain",.84f},{"release",.095f},{"level",.85f}});
add("wavetable", "Glass Pluck", {
    {"position",.14f},{"wave",.69f},{"unison",2.f},{"cutoff",7200.f},{"resonance",1.15f},
    {"attack",.002f},{"decay",.14f},{"sustain",.045f},{"release",.32f},{"level",.68f}});
add("wavetable", "Cloud Pad", {
    {"position",.82f},{"wave",.58f},{"unison",2.f},{"cutoff",2500.f},{"resonance",.8f},
    {"attack",.42f},{"decay",.85f},{"sustain",.75f},{"release",2.3f},{"level",.65f}});
add("wavetable", "Pulse Lead", {
    {"position",.2f},{"wave",.94f},{"unison",2.f},{"cutoff",4600.f},{"resonance",1.f},
    {"attack",.012f},{"decay",.24f},{"sustain",.64f},{"release",.22f},{"level",.56f}});
add("sampler", "Clean Electric Guitar", {{"map",1.f},{"attack",.001f},{"release",.14f},{"level",.82f}});
add("sampler", "Spanish Nylon Guitar", {{"map",2.f},{"attack",.001f},{"release",.21f},{"level",.84f}});
add("sampler", "Clean DI Guitar", {{"map",3.f},{"attack",.001f},{"release",.105f},{"level",.82f}});
add("sampler", "Muted Electric Guitar", {{"map",1.f},{"attack",.002f},{"release",.034f},{"level",.77f}});
add("sampler", "Nylon Swell", {{"map",2.f},{"attack",.085f},{"release",.49f},{"level",.91f}});
add("sampler", "Tight Chop", {{"root",60.f},{"tune",0.f},{"attack",.001f},{"release",.035f},{"level",.8f}});
add("sampler", "Soft Swell", {{"root",60.f},{"tune",0.f},{"attack",.18f},{"release",.78f},{"level",.86f}});
// Sampler adds tune to the root note before subtracting it from the played note.
add("sampler", "Octave Down", {{"root",60.f},{"tune",12.f},{"attack",.008f},{"release",.35f},{"level",.75f}});
add("drumrack", "Low Thump", {{"tone",.04f},{"level",.8f}});
add("drumrack", "High Toms", {{"tone",.8f},{"level",.72f}});

add("beatbox", "Deep 808", {{"kit",0},{"decay",1.18f},{"snap",.32f},{"drive",.17f},{"color",.42f}});
add("beatbox", "Warehouse 909", {{"kit",1},{"snap",.74f},{"drive",.53f},{"color",.63f},{"level",.76f}});
add("beatbox", "Pocket 606", {{"kit",2},{"decay",.88f},{"snap",.46f},{"color",.67f},{"width",.4f}});
add("beatbox", "Gated 80s", {{"kit",3},{"drive",.38f},{"width",.94f},{"snap",.61f},{"color",.43f}});
add("beatbox", "Steel Room", {{"kit",4},{"decay",.94f},{"snap",.82f},{"drive",.25f},{"width",.83f},{"color",.62f}});

add("arpeggiator", "Slow Pulse", {{"rate",4.f},{"octaves",1.f}});
add("arpeggiator", "Octave Ladder", {{"rate",8.f},{"octaves",2.f}});
add("arpeggiator", "Rapid Climb", {{"rate",16.f},{"octaves",3.f}});
add("chord", "Minor Triad", {{"mode",1.f}});
add("chord", "Power Fifth", {{"mode",2.f}});
add("velocity", "Soft Touch", {{"scale",.74f},{"offset",0.f}});
add("velocity", "Even Dynamics", {{"scale",.52f},{"offset",36.f}});
add("velocity", "Accent Lift", {{"scale",1.24f},{"offset",-14.f}});

add("tape", "Studio 15", {{"drive",5.f},{"memory",.38f},{"bump",1.7f},{"bias",.12f},
    {"loss",.24f},{"wow",.035f},{"flutter",.025f},{"output",-1.f}});
add("tape", "Fast Reel", {{"speed",2},{"drive",3.5f},{"memory",.16f},{"bump",.6f},{"loss",.08f},{"output",-.5f}});
add("tape", "Drum Slam", {{"speed",1},{"drive",13.f},{"memory",.52f},{"bump",3.2f},
    {"bias",-.18f},{"loss",.18f},{"mix",.52f},{"output",-2.f}});
add("tape", "Old Cassette", {{"speed",0},{"drive",7.f},{"memory",.54f},{"bias",.27f},{"bump",2.2f},
    {"loss",.62f},{"wow",.24f},{"flutter",.35f},{"wear",.42f},{"hiss",.18f},{"output",-1.f}});
add("tape", "Warped Keys", {{"speed",0},{"drive",6.f},{"memory",.3f},{"loss",.41f},
    {"wow",.54f},{"flutter",.15f},{"wear",.24f},{"output",-1.f}});
add("analog", "Moving Console", {{"lowSpread",0},{"upperFlavor",2},{"upperDrive",5},{"upperRate",1.5f},{"lowDrive",2.f},{"midDrive",6.f},{"highDrive",4.f},
    {"lowFlavor",1},{"midFlavor",2},{"highFlavor",2},{"tolerance",.42f},{"drift",.44f},
    {"speed",.28f},{"lowMotion",0.f},{"react",.32f},{"output",-.6f}});
add("analog", "Amp Bloom", {{"lowX",220.f},{"highX",3900.f},{"lowDrive",2.f},{"midDrive",12.f},
    {"highDrive",3.f},{"lowFlavor",1},{"midFlavor",0},{"highFlavor",2},{"react",.71f},
    {"midMotion",.92f},{"tolerance",.31f},{"drift",.32f},{"mix",.72f},{"output",-1.f}});
add("analog", "Iron Bass", {{"lowSpread",0},{"midX",510},{"upperDrive",3.f},{"lowX",140.f},{"highX",1400.f},{"lowDrive",11.f},{"midDrive",7.f},
    {"highDrive",1.f},{"lowFlavor",1},{"midFlavor",0},{"lowMotion",0},{"tolerance",.1f},
    {"midMotion",.24f},{"drift",.18f},{"output",-1.5f}});
add("analog", "Frayed Drums", {{"lowSpread",0},{"upperDrive",12},{"upperFlavor",3},{"lowDrive",6.f},{"midDrive",14.f},{"highDrive",11.f},
    {"midFlavor",3},{"highFlavor",1},{"lowMotion",0.f},{"speed",.72f},{"react",.68f},
    {"drift",.4f},{"tolerance",.43f},{"mix",.46f},{"output",-1.f}});
add("analog", "Floating Air", {{"highX",5200.f},{"lowDrive",0.f},{"midDrive",4.f},{"highDrive",10.f},
    {"midFlavor",2},{"highFlavor",0},{"lowMotion",0.f},{"midMotion",.37f},{"highMotion",1.f},
    {"drift",.78f},{"tolerance",.68f},{"speed",.19f},{"mix",.63f},{"output",-.5f}});

add("analog","Stereo Circuit",{{"lowX",155},{"midX",720},{"highX",4400},
    {"lowDrive",3},{"midDrive",7},{"upperDrive",9},{"highDrive",6},
    {"lowFlavor",1},{"midFlavor",0},{"upperFlavor",2},{"highFlavor",3},
    {"lowSpread",0},{"lowMotion",0},{"midSpread",.44f},{"midMotion",.54f},{"midRate",.72f},{"midLean",-.22f},
    {"upperSpread",.76f},{"upperMotion",.69f},{"upperLean",.26f},{"upperRate",1.38f},
    {"highSpread",.87f},{"highMotion",.93f},{"highRate",1.94f},
    {"tolerance",.67f},{"drift",.56f},{"speed",.41f},{"mix",.83f},{"output",-1.4f}});
add("analog","Split Personality",{{"lowSpread",0},{"lowMotion",0},{"midFlavor",1},{"midLean",-.73f},
    {"upperFlavor",0},{"upperLean",.8f},{"upperDrive",10},{"upperRate",2.2f},{"highLean",.16f},
    {"tolerance",.94f},{"drift",.48f},{"mix",.68f},{"output",-1}});
add("analog","Still Iron",{{"lowFlavor",1},{"midFlavor",1},{"upperFlavor",1},{"highFlavor",1},
    {"lowSpread",0},{"midSpread",.34f},{"upperSpread",.71f},{"highSpread",.95f},
    {"drift",0},{"react",0},{"tolerance",.75f},{"midDrive",9},{"upperDrive",7},{"output",-1.2f}});
add("analog","Linked Motion",{{"tolerance",0},{"drift",.84f},{"lowMotion",0},{"midRate",.54f},
    {"upperRate",1.4f},{"highRate",3.2f},{"speed",.27f},{"mix",.72f}});
add("analog","Classic Console",{{"bands",0},{"lowDrive",2},{"midDrive",6},{"highDrive",4},
    {"midFlavor",2},{"tolerance",.42f},{"drift",.44f},{"speed",.28f},{"lowMotion",0},{"react",.32f},{"output",-.6f}});

add("deesser","Vocal S",{{"threshold",-30},{"range",6},{"freq",6800},{"q",1.9f}});
add("deesser","Cymbal Tamer",{{"threshold",-23},{"range",4},{"freq",9300},{"q",1.1f},{"release",125}});
add("deesser","Pick Noise",{{"freq",3700},{"range",5},{"mode",1},{"attack",.2f},{"release",38}});
add("transient","Extra Snap",{{"attack",6},{"body",-3},{"length",14},{"output",-2}});
add("transient","Tight Room",{{"attack",2},{"body",-9},{"length",9},{"release",260}});
add("transient","Round Pick",{{"attack",-4},{"body",1.5f},{"length",12},{"hpf",650}});
add("imager","Open Sides",{{"width",1.32f},{"bass",140},{"spread",.18f},{"output",-.8f}});
add("imager","Center Bass",{{"bass",170},{"width",1.08f}});
add("imager","Side Check",{{"listen",2}});
add("autopan","Slow Sway",{{"rate",.28f},{"depth",.43f}});
add("autopan","Amp Tremolo",{{"rate",4.2f},{"phase",0},{"depth",.53f},{"shape",.18f}});
add("autopan","Chopped",{{"wave",3},{"rate",3},{"phase",0},{"depth",.92f}});
add("clipper","Drum Caps",{{"drive",4},{"ceiling",-1.5f},{"knee",.18f}});
add("clipper","Hard Stop",{{"drive",0},{"ceiling",-1},{"knee",0}});
add("clipper","Soft Edge",{{"drive",2},{"ceiling",-.6f},{"knee",.63f}});
add("crusher","Vintage Keys",{{"hold",3},{"bits",11},{"cutoff",8200},{"mix",.47f}});
add("crusher","Eight Bit",{{"bits",8},{"hold",6},{"mix",1},{"cutoff",11000}});
add("crusher","Broken Radio",{{"bits",5},{"hold",13},{"cutoff",3900},{"dither",.3f},{"mix",.8f}});
