// Included inside Engine.cpp's private namespace. Units are MIDI ticks,
// velocities and percent unless otherwise specified.
struct Player {
    int pocket, snap, opening, ghosts, range, left, doubles, phrase;
    uint16_t kickAnswer, snareAnswer, hatAccent;
};
// Each row of three is ordered like the player selector. Pocket/snap set
// lead/lag by limb. Doubles is a minimum kick recovery time in milliseconds.
constexpr Player musicians[] = {
    { 5, 5,15, 70,22,5,108, 4,0x0040,0x0000,0x1111}, // Ash
    {-6,-2,55, 91,18,7, 84, 7,0x4080,0x8000,0x4141}, // Jett
    { 1, 3,24,145,29,3, 74, 9,0x0820,0x0400,0x2121}, // Cole
    {-4, 0,45, 60,20,5, 72,10,0x4042,0x0000,0x1111},
    {-7,-3,65, 82,26,4, 65,15,0x8280,0x2000,0x5151},
    { 2, 3,38,125,24,3, 60, 6,0x0844,0x0040,0x8888},
    { 8, 4,29, 95,28,7,105, 2,0x0080,0x0200,0x4141},
    {-3, 6,42,110,25,6, 95,13,0x4200,0x0800,0x1414},
    { 5, 8,17,135,32,5,110, 8,0x0220,0x4000,0x4444},
    { 4, 3,13, 66,26,6,120, 1,0x0080,0x0000,0x1111},
    {-4, 1,36, 77,19,4,108,16,0x4004,0x0200,0x4444},
    { 7, 5,27,133,32,8,104, 9,0x0402,0x4000,0x1212},
    {-3,-1, 9, 50,14,4, 98, 5,0x0800,0x0000,0x5555},
    {-6, 0,20, 73,19,3, 89,13,0x4004,0x0400,0x2222},
    { 3, 3,39,105,27,5, 83, 3,0x8040,0x0080,0x8484},
    {-1, 2,18, 76,19,4,105, 4,0x0080,0x0000,0x1111},
    {-5, 1,41,100,23,5, 92,12,0x4200,0x4000,0x5151},
    { 4, 6,30,116,29,6, 97, 8,0x0880,0x0040,0x1414},
    { 9, 9,43, 74,32,8,112, 3,0x0004,0x0000,0x1111},
    { 5, 6,68, 68,27,7, 95, 7,0x4400,0x8000,0x4141},
    {10, 4,35,123,34,6,101, 5,0x8200,0x0020,0x2121},
    {-6,-2,25, 30,12,2, 53,15,0x0088,0x0000,0x5555},
    {-8,-4,54, 45,14,3, 47,11,0x2222,0x0200,0x4444},
    {-2, 2,37, 89,19,2, 50,10,0x8080,0x0080,0x1111},
    { 4, 7,30, 75,28,7, 78, 5,0x0440,0x0000,0x1111},
    {-2, 5,46, 92,24,5, 69, 6,0x4200,0x4000,0x1414},
    { 6, 3,28,119,31,4, 62, 9,0x0840,0x0800,0x4141},
    { 0, 0,29, 40,12,1, 80,12,0x0040,0x0000,0x4444},
    {-2, 1,42, 63,17,2, 75,16,0x0280,0x4000,0x8888},
    { 3, 4,33, 84,21,3, 87,13,0x8400,0x0080,0x2222},
    { 0, 0, 8, 24, 9,1, 62,17,0x8000,0x0000,0x9999},
    {-3,-1,29, 50,16,2, 57,10,0x2020,0x0200,0x5555},
    { 2, 3,19, 78,19,4, 69,14,0x0802,0x8000,0x4141},
    { 0, 0,41, 24,14,1, 78,12,0x0800,0x0000,0x4444},
    {-2, 1,58, 43,19,2, 70,13,0x8020,0x0040,0x8888},
    { 1, 2,36, 72,22,3, 68,16,0x2040,0x0200,0x1414},
    { 3, 2, 0, 66,25,5, 86, 7,0x0104,0x1040,0x1041}, // Nour
    { 8, 6, 0, 47,30,6,102, 2,0x0248,0x0400,0x1249}, // Eira
    {-3, 1, 0, 28,35,4, 80, 5,0x0088,0x1010,0x1111}  // Ren
};
static_assert(std::size(musicians)==std::size(patterns)/60*3);

// Right-aligned two-beat vocabulary. S snare, H/M/L toms, K kick,
// O open hat, C crash, F flam, D drag, B double, dot rest.
constexpr const char* vocabulary[] = {
    ".......S","......SS","S.S.SHML","S.HHMMML","S.LLMHHH","SHSMSLSL",
    "S.F.S.HF","S.D.H.MD","S.BBHHMB","SHMSHMLL","SSHHMMLL","SHKMSKLS",
    "SSSSSSSS","S.H.S.LC","S...S..L","SKKHKKLS","S.O.S.SO","S.S....."
};
struct Candidate {
    int time, part, power, priority;
    bool fill;
};
struct Limb { int tick=-10000, last=-1; };

// Reserve the two hands and feet by priority. The deadline is per limb
// and increases for a reach across the kit. Explicit pencil edits win.
struct Limbs {
    Limb limb[4];
    int lastKick = -10000, kickFoot = 2;
    int claim(const Candidate& n,int bpm,int mode,const Player& profile) {
        const bool foot = n.part==0 || n.part==4;
        const bool doubleKick = n.part==0 && (n.time-lastKick < profile.doubles*bpm*16/1000 ||
            (profile.doubles<=80 && n.time-lastKick<=320));
        int preferred = foot ? (n.part==4 ? 3 : (doubleKick ? (kickFoot^1) : 2)) : (n.part==1 ? 1:0);
        if (!foot && n.fill && n.time-max(limb[0].tick,limb[1].tick)<=260) {
            // Alternate the lead during a run. A floor tom is easier to
            // reach with the right hand, especially after a snare accent.
            preferred=n.part==9 ? 0 : (limb[0].tick>limb[1].tick ? 1:0);
        }
        if (mode==3) return preferred;
        for (int attempt=0;attempt<2;++attempt) {
            int idx = preferred ^ attempt;
            if (n.part==4 && idx!=3) continue;
            if (n.part==0 && idx==3 && !doubleKick) continue;
            auto& l = limb[idx];
            const bool travel = (l.last==9 && (n.part==5 || n.part==2 || n.part==3)) ||
                                (n.part==9 && (l.last==5 || l.last==2 || l.last==3));
            const int ms = foot ? profile.doubles : (travel ? 125 : 66);
            const int limit = max(1,ms*bpm*16/(mode==1 ? 1000:1500));
            if (n.time-l.tick < limit) continue;
            l = {n.time,n.part};
            if (n.part==0) { lastKick=n.time; kickFoot=idx; }
            return idx;
        }
        if (n.priority>=90) {
            limb[preferred]={n.time,n.part};
            return preferred;
        }
        return -1;
    }
};

// Orchestration is independent of the two editable lanes. Use the regular
// kit unless the user explicitly routes this slot into the five free voices.
int mappedPart(const DRSlot& s,int part) {
    constexpr int custom[] = {10,11,12,12,12,5,12,13,14,14};
    return s.genre==12 && s.customPercussion ? custom[part] : part;
}
int writtenPart(char symbol) {
    switch (symbol) {
        case 'r': case 'R': return 6;
        case 'o': case 'O': return 2;
        case 't': case 'T': return 7;
        case 'm': case 'M': return 8;
        case 'l': case 'L': return 9;
        default: return 3;
    }
}

// Two-beat phrases for AUTO, in player order. A quiet answer, a turn and
// a stronger lead-in. A short fill reads the tail, with the last stroke
// still in place. Manual picks use the original 18 families unchanged.
struct Phrases { const char *quiet, *turn, *drive; };
constexpr Phrases phrases[] = {
    {"S...S..S", "S.S.S.HM", "S.SSHHML"}, // Ash
    {"S.O.S.SO", "S.SKSHML", "SKSSHMLL"}, // Jett
    {"S..HS.HS", "SH.KM.SL", "SHSKMHLK"}, // Cole
    {"S...L..S", "S.H.S.ML", "SKHLKMLL"}, // Rex
    {"S.K.S.KL", "SKKHSKML", "SKKSHMLL"}, // Storm
    {"S..KS.HK", "SKHSKMKS", "SKHKMKLS"}, // Axel
    {"H...S..S", "S..HS.MS", "S.HSS.ML"}, // June
    {"O.S.S..O", "S.OSH.SO", "S.OHHMLO"}, // Kit
    {"S..HS..F", "H.S.M.HS", "S.HSMHLS"}, // Milo
    {"S...S..O", "S...S.HS", "S.H.S.HM"}, // Luna
    {"O...S.SO", "S.O.S.HO", "S.OHS.SO"}, // Iris
    {"H..SS..H", "S.H.M.SH", "S.HHM.SL"}, // Sol
    {"S...S..S", "S.S.S.SL", "S.SLS.SL"}, // Grey
    {"S.O.S..O", "S.SOS.SO", "S.OSSSSO"}, // Lux
    {"L...M..L", "L.M.L.HM", "LMLMHMLL"}, // Vex
    {"S...S..F", "S.S.S.HM", "SSHSHHMS"}, // Sky
    {"S.O.S.SO", "S.SOH.MO", "S.SSHMLO"}, // Remy
    {"S..HS..M", "S.HKS.MS", "SHSSMKLS"}, // Finn
    {"L...S..L", "S...M.LL", "S.L.S.ML"}, // Fern
    {"S...L..F", "S.LKS.ML", "SSKHMLLL"}, // Wade
    {"L..HS..S", "L.S.M.LS", "LHSKMSLL"}, // Glen
    {"K.S.K.KS", "SKSKSKKS", "SKKSKKLS"}, // Frost
    {"L...L.ML", "L.M.L.HL", "LMLHKMLL"}, // Rune
    {"O.S.S..O", "S.KOS.HS", "SKOSHMLS"}, // Nyx
    {"L...S..L", "S...H.ML", "L.M.S.HL"}, // Vale
    {"S...H..F", "H.M.L.ML", "SHHMMKLL"}, // Raven
    {"S..KM.SH", "SKH.MKSL", "HKSMKMLS"}, // Thorn
    {"S...S..O", "S.S.S.SO", "S.SSSSSO"}, // Neon
    {"O...S.SO", "S.OSSSSO", "SSSSOSSO"}, // Nova
    {"S..KS..S", "S.KSS.KO", "SKSSKSSO"}, // Echo
    {"S...S..K", "S.K.S.KS", "SKSKSKKS"}, // Hex
    {"K.S.K.SK", "KSSKSSKS", "KSKSSKSS"}, // Volt
    {"L..KS..L", "L.KMS.KL", "LKSMLKSL"}, // Rust
    {"S...S..O", "S.O.S.SO", "S.S.SSSO"}, // Kai
    {"S.S.S.SO", "S.SSSSSS", "SSSSSSSO"}, // Flux
    {"S..KS..O", "SK.SSKSO", "SSKSSKSO"}, // Jet
    {"S..KS..D", "K.SDS.KS", "KSDSKSHS"}, // Nour
    {"K...S..K", "K.S.K.HS", "K.SHK.ML"}, // Eira
    {"L...M..L", "L.M.L.HL", "LMLHMLHL"}, // Ren
};
static_assert(std::size(phrases)==std::size(musicians));
static_assert([]{
    for(const auto& p:phrases) for(const char* line:{p.quiet,p.turn,p.drive}) {
        for(int j=0;j<8;j++) {
            switch(line[j]) {
                case '.': case 'S': case 'H': case 'M': case 'L': case 'K':
                case 'O': case 'F': case 'D': break;
                default: return false;
            }
        }
        if(line[7]=='.' || line[8]) return false;
    }
    return true;
}());

// Song-local history contains musical choices only. Rebuilding the score,
// auditioning a boundary and exporting it all start with the same state.
struct History {
    int last=-1;
    Exit arrival=Exit::normal;
    bool crashAhead=false;
};
int chooseFamily(const DRSlot& s,const Player& player,int bar,int detail,
                 int available,Exit motion,const Draw& dice,int last) {
    if (motion==Exit::stop) return 17;
    if (s.feel.family) return s.feel.family-1;
    if (available==1) return 0;
    if (motion==Exit::release) return detail<35 ? 0 : 1;
    if (available<=2 || detail<15) return detail<10 ? 0 : 1;
    const auto& chart=scoreFor(s.genre,s.player,s.pattern);
    const bool quiet=chart.hand=='s' || chart.role=='i';
    const bool drive=motion==Exit::build || (detail>=52 && !quiet);
    // Start in the drummer's vocabulary. Keep short answers tight, and
    // reserve longer rudiments for a tempo and window that can fit them.
    const int preferred=drive ? 20 : (quiet || detail<32 ? 18:19);
    const bool electronic=s.genre>=9 && s.genre<=11;
    const bool fast=s.feel.bpm>165;
    int alt=player.phrase;
    if (electronic) alt=s.genre==10 ? 11:16;
    else if (s.genre==12) alt=s.player==0 ? 8 : s.player==1 ? 6:5;
    else if (s.genre==7) alt=s.player==0 ? 15 : s.player==1 ? 3:16;
    else if (fast) alt=chart.hand=='t' ? 3:11;
    else if (chart.hand=='t') alt=5;
    else if (detail>=72 && available>=4) alt=detail>=90 ? 10:9;
    else if (quiet) alt=1;
    const int choices[]={preferred,alt,drive ? 19:18,
                         electronic ? 12 : drive ? 2 : (fast ? 1:6)};
    int pick=dice(bar,48,100)<s.feel.variety ? 1+dice(bar,49,3) : 0;
    if (!s.locked && s.feel.variety>0 && choices[pick]==last)
        pick=choices[0]!=last ? 0 : (choices[1]!=last ? 1:3);
    return choices[pick];
}

const char* phraseLine(const DRSlot& s,int family) {
    if (family<18) return vocabulary[family];
    const auto& v=phrases[s.genre*3+s.player];
    return family==18 ? v.quiet : family==19 ? v.turn : v.drive;
}

int phraseVelocity(int raw) {
    // A soft knee keeps fills from pinning OneShot at the top sample layer.
    const int above=max(0,raw-100);
    return raw<=100 ? raw : 100+27*above/(above+30);
}

void makeFill(std::vector<Candidate>& notes,const DRSlot& s,
              int bar,int strength,int detail,int start,int energy,const Draw& dice,
              int family,Exit motion,bool landingCrash) {
    const auto& f=s.feel;
    const int available=16-start;
    const char* line=phraseLine(s,family);
    const int bpm=std::clamp(f.bpm,30,320);
    // Grace spacing follows real time. Preserve the main stroke at high
    // tempos by shortening the ornament before cutting the accent.
    const int flam=std::clamp(27*bpm*16/1000,36,92);
    const int drag=std::clamp(34*bpm*16/1000,44,86);
    auto strike = [&](int tick,int part,int power,bool grace=false) {
        if (tick<start*240 || tick>=DRBarTicks) return;
        const int cell = drCell(s.controls[1],s.eighths,tick);
        // Keep manual orchestrations literal. In AUTO only the answering
        // strokes move to toms, except for written tom and percussion grooves.
        if (!f.family && s.genre!=12 && part>=7 && scoreFor(s.genre,s.player,s.pattern).hand!='t') {
            const int chance=motion==Exit::build ? 55 : 32;
            if (cell<13 || dice(tick,51,100)>=chance) part=1;
        }
        if (part<2 && s.edits[(bar*16+cell)*2+part]) return;
        if (part==0) power=power*(55+f.kick*45/100)/100;
        const int nuance = (dice(tick,53,21)-10)*f.variety/100;
        // Keep some headroom for the landing at high XY and power settings.
        // At fast tempi alternating hands do more of the work on a roll.
        const int rebound = (cell-start)%2 ? min(9,max(0,(f.bpm-120)/10)) : 0;
        const int raw = power+nuance-rebound;
        notes.push_back({tick,part,max(1,raw),grace ? 48:72,true});
    };
    const int weight=min(100,strength*4);
    auto powerAt = [&](int t) {
        // Move continuously from a restrained pickup to a rising accent.
        // Keep fractional strengths through the final velocity calculation.
        const int distance=DRBarTicks-t;
        const int ramp=distance*(750+detail*24)/(available*240);
        const int contour=(t/240)%4==0 ? 9 : (t/240)%2 ? -8 : 2;
        const int phase=100-distance*100/(available*240);
        const int shape=motion==Exit::build ? phase*14 :
                        motion==Exit::release ? -phase*16 : 0;
        const int v=energy*84-2280+f.power*45+strength*19+detail*contour-ramp+shape;
        return max(1,(v*(2400+weight*76)+500000)/1000000);
    };
    const bool tuple = (family==9 || family==10) && available>=4;
    for (int i=start;i<16;++i) {
        int t=i*240+drDelay(s.controls[1],s.eighths,i);
        if (tuple && i>=12) break;
        char symbol = line[i-8];
        if (family==17 && i==start) symbol='S';
        if (family==17 && i>start) continue;
        if (family>=18 && i!=15 && symbol!='.' && i%2 && detail<40 &&
            dice(i,60,40)>=detail && i!=start) continue;
        if (symbol=='.' && detail>60 && family>1 && dice(i,54,100)<detail-55) symbol='S';
        if (!f.family && family!=17 && i<15 && i%2 && f.variety>0) {
            // Exchange a weak subdivision for air or a light answer. Keep
            // the accents and landing intact, even at maximum variety.
            if (symbol=='S' && dice(i,64,200)<f.variety*(105-detail)/100)
                symbol='.';
            else if (symbol=='.' && dice(i,65,150)<f.variety*detail/100)
                symbol='S';
        }
        if (symbol=='.') continue;
        const int pickup = i%2 && i<15 && family!=17 ?
            std::clamp(64+detail-dice(i,55,55),0,100) : 100;
        if (!pickup) continue;
        int v=powerAt(t)+(i==15 ? 6 : 0)-(i%2 && i!=15 ? 13 : 0);
        v=v*pickup/100;
        int part=1;
        switch(symbol) {
            case 'H': part=7; break;
            case 'M': part=8; break;
            case 'L': part=9; break;
            case 'C':
                // A crash is already reserved for the incoming downbeat.
                // Lead into it with an open hat, respecting both part mutes.
                part=landingCrash && !muted(s,5) && !muted(s,2) ? 2 : 5;
                break;
            case 'O': part=2; break;
            case 'K': part=f.kick>0 ? 0:1; break;
            case 'F': strike(t-flam,1,v*45/100,true); break;
            case 'D':
                if (bpm<=170 || f.mode==3) strike(t-2*drag,1,v*38/100,true);
                strike(t-drag,1,v*58/100,true);
                break;
            case 'B': strike(t-120,1,v*68/100,true); break;
        }
        // Keep the last hand free to land on a downbeat after a fast tom run.
        if (i==15 && part>=7 && f.bpm>175 && !f.family && motion==Exit::build) part=1;
        strike(t,part,v);
        if (part!=0 && dice(i,58,140)<f.kick && i%2==0 && (s.genre!=12 || i%4==0))
            strike(t,0,v-9);
    }
    if (tuple) {
        const int strokes=family==9 ? 3:6;
        for (int j=0;j<strokes;++j) {
            const int tick=2880+j*960/strokes;
            const int part=j==0 ? 1 : 7+min(2,j*3/strokes);
            strike(tick,part,powerAt(tick)-(j%2 ? 6:0));
        }
    }
}

// Openings are planned at phrase boundaries. A sustained hand pattern
// gets a stable accent shape and one answer per pair of bars.
int timekeeper(const DRSlot& s,const PatternScore& chart,const Player& player,
               const Draw& dice,int bar,int i,bool plain) {
    if (chart.hand=='r') return 6;
    if (chart.hand=='d' && i%4==2) return 2;
    if (chart.hand=='o' && (i==6 || i==14)) return 2;
    if (plain && !s.lane[3] && s.controls[5]<=50) return 3;
    const bool lift=chart.role=='p' || chart.role=='c' || chart.role=='d';
    const bool motor=chart.hand=='m' || s.genre==10;
    const int openness=std::clamp(player.opening+(s.controls[6]-60)/3+
        (chart.hand=='x' ? 26 : 0)+(lift ? 9 : -6),0,100);
    const bool offbeat=i%4==2;
    if (chart.hand=='x' && dice(bar/2,84,100)<openness && offbeat) return 2;
    const int release=chart.hand=='f' && s.genre==4 ? 15:14;
    // A motorik pulse stays closed until the end of the phrase.
    if (motor && !(bar%4==3 && i==release)) return 3;
    if (i==release || (i==6 && (bar%2 || lift))) {
        const int opening=openness+(bar%2 ? 9:0);
        if (dice(bar*16+i,7,100)<opening) return 2;
    }
    if (offbeat && !motor && chart.hand!='f' && i!=14 &&
        dice(bar*16+i,8,100)<(s.genre==3 ? 13:6)) return 4;
    return 3;
}

int handLevel(const DRSlot& s,const PatternScore& chart,const Player& player,
              int bar,int i,bool accent,bool added,int part) {
    const int beat=i/4;
    const int subdivision=i%4;
    int shape=accent ? 0 : -player.range;
    if (chart.hand=='f' || chart.hand=='p') {
        // Downstroke, rebound, upstroke and quiet preparation.
        constexpr int motion[]={0,-16,-5,-19};
        shape=shape*2/3+motion[subdivision];
    } else if (i%2) shape-=12;
    if (part==2) shape+=7;
    if (added) shape-=11;
    if (s.genre==4 || s.genre==10) shape=shape*3/4;
    if (s.genre==6 && beat==2) shape+=4;
    if (s.genre==8 && i==0) shape+=5;
    if (s.genre<9 && bar%2 && beat==3) shape+=3;
    return shape;
}

// Each subdivision has a stable place in the sweep. Bring in upbeats
// before sixteenths and favor the last pickup in a pair of bars. Fade
// the quietest notes near their threshold instead of rerolling the bar.
int subdivisionRank(int bar,int i,const Draw& dice) {
    constexpr int order[]={6,2,4,0};
    const int rank=order[i/4]+(bar%2 ? 0:1);
    return (i%2 ? 7+rank*10+(i%4==1 ? 18:0) : 3+rank*6)
           +dice(bar*16+i,52,7);
}

bool livePhrase(DRScore& out,const DRSlot& s,int bars,Exit exitMode,DRRules rules,bool entry,uint32_t visit,History& history) {
    const auto& f=s.feel;
    const auto& c=s.controls;
    const int g=s.genre, d=s.player;
    const auto& player=musicians[g*3+d];
    const int bpm=std::clamp(f.bpm,30,320);
    const PadResponse pad(s);
    const auto& chart=scoreFor(g,d,s.pattern);
    const bool plain=g==0 && s.pattern==0 && d==0;
    const uint32_t id=uint32_t(g*90+d*30+s.pattern+1);
    const int pass=(s.phase+(s.frozen ? 0:visit))%4;
    constexpr int arc[]={0,60,30,100};
    const int amount=s.evolution*arc[pass]/100;
    auto depth=[&](int voice){ return s.held&(1u<<voice) ? 0:amount; };
    auto draw=[&](int voice){
        return Draw{s.lane[voice]*747796405u+id};
    };
    const int hat=s.customPercussion ? 12:3;
    // A ride-led chart owns its own extra subdivisions as well as its touch.
    const int pulseVoice=chart.hand=='r' ? 6 : hat;
    const Draw grooveDice=draw(pulseVoice);
    const uint32_t variation=s.locked || !f.variety ? 0 :
        ((s.frozen ? 0:visit)+(amount>=40 ? pass*11u:0u))*0x9e3779b9u;
    const Draw fillDice{f.fillSeed*747796405u+id+variation};
    std::vector<Candidate> notes;
    notes.reserve(96);
    Limbs limbs;
    bool ending=false;
    for(int bar=0;bar<bars;++bar) {
        notes.clear();
        const int base=bar*DRBarTicks;
        const auto motion=bar==bars-1 ? exitMode : Exit::normal;
        const bool big=motion==Exit::build;
        int strength=strengthAt(c[2],bars-1-bar,big);
        if (motion==Exit::straight || motion==Exit::carry) strength=0;
        if (motion==Exit::release) strength=(strength*2+2)/3;
        const int detail=std::clamp(c[3]+(big ? 22 : motion==Exit::release ? -18:0),0,100);
        const int cap=1+(f.length*7+50)/100;
        const int width=strength ? min(cap,2+strength*6/100+(big ? 2:0)) : 0;
        const int family=chooseFamily(s,player,bar,detail,width,motion,fillDice,history.last);
        // Single and double pickups replace only their own strokes.
        int start=16-min(width,family==0 ? 1 : family==1 ? 2 : 8);
        // A rest before the first pickup belongs to the groove. Don't
        // erase a backbeat just because the fill window begins there.
        const auto line=phraseLine(s,family);
        if (family!=17) while(start<15 && line[start-8]=='.') ++start;
        const int energy=pad.energy;
        const Draw response{id+uint32_t(pass)*2654435761u+uint32_t(bar/2)};
        const bool downbeat = bar==0 ? entry : rules.after && ending;
        ending=false;
        if (downbeat) notes.push_back({0,5,energy+11,95,false});
        const int kicks=chart.kicks[bar%2], snares=chart.snares[bar%2];
        const int pulse=chart.pulse[bar%2];
        const bool handsBusy=chart.hand=='b' || chart.hand=='f' || chart.hand=='m';
        for(int i=0;i<16;++i) {
            const int step=bar*16+i, bit=1<<i;
            const int tick=i*240+drDelay(c[1],s.eighths,i);
            const bool inside=i>=start;
            const bool accent=chart.hand=='m' ? i%4==0 : (player.hatAccent & bit)!=0;
            const int rank=subdivisionRank(bar,i,grooveDice);
            // Keep the first kick, quarter notes, snare line and pencil
            // edits. The drummer's answer can become a pickup on BUSY.
            const bool secondary=i%4 && (kicks&(bit-1));
            const bool pickup=(player.kickAnswer&bit) || (i==(bar%2 ? 14:6));
            const int threshold=(player.kickAnswer&bit ? 24:58)+(bar%2 ? 0:12);
            for(int part=0;part<2;++part) {
                const int edit=s.edits[step*2+part];
                if (edit) {
                    if (edit>0) notes.push_back({tick,part,energy,100,false});
                    continue;
                }
                if (inside && (part==1 || i%4 || family==17 || g==12)) continue;
                if ((part ? snares:kicks)&bit) {
                    const int removeAt=(i%2 ? 20:55)+(i*7+bar%2*17)%39;
                    if (!part && secondary && -pad.density>=removeAt) continue;
                    const bool answer=(bar%2) && ((part ? player.snareAnswer : player.kickAnswer)&bit);
                    const int phrasing=g==7 && part && (snares & (snares-1)) && i%4>=2 ? -8 :
                        g==12 && (player.hatAccent & bit) ? 7 : 0;
                    const int liftHit=(part ? 5+d*2 : (i%4 ? -6 : 4))+(answer ? 3:0)+phrasing;
                    const int shade=!part && secondary ? pad.density/6 : 0;
                    notes.push_back({tick,part,energy+liftHit+shade,80,false});
                } else if (!inside && !part && g!=12 && g!=7 && i%4 && pickup &&
                           !(snares&bit) && !(kicks&((bit>>1)|(bit<<1))) &&
                           pad.density>=threshold) {
                    notes.push_back({tick,0,energy-24+min(16,(pad.density-threshold)/2),70,false});
                } else if (!inside && i%4 && c[4]) {
                    const int lane=mappedPart(s,part);
                    auto ghost=draw(15);
                    const int evolve=min(depth(lane),depth(15));
                    if(response(step,89,100)<evolve) ghost.key+=pass*7919u;
                    const int targets=part ? snares : kicks;
                    const bool pickup=i<15 && (targets&(bit<<1));
                    const int limit=c[4]*player.ghosts*(pickup ? 130 : handsBusy ? 62:90)/10000;
                    const int chance=ghost(step,part+1,part ? 258:515);
                    const bool reply=part && i==3 && bar%4==1 && pickup && !handsBusy;
                    if (chance<limit || reply) {
                        // Independent touch curves. Existing ghosts grow in
                        // strength while newly admitted ones enter softly.
                        const int slope = 22+ghost(step,4,22);
                        const int basePower = 13+ghost(step,6,10);
                        const int v = basePower+(c[4]*slope+ghost(step,9,100))/100;
                        const int fade = reply ? min(100,c[4]*5) : min(100,(limit-chance)*6);
                        const int level=v*(50+fade/2)/100;
                        notes.push_back({tick,part,level+level*pad.touch/120,35,false});
                    }
                }
            }
            if (inside || (downbeat && !i && !muted(s,5) && g!=12)) continue;
            // Maintain the stock variation at home. Pull out lighter
            // subdivisions on the left without silencing the main pulse.
            const int room=max(0,pad.home[5]-40);
            const int removeAt=(i%2 ? 8:25)+(rank*5+bar*7)%70;
            const int shade=i%4 ? pad.density/7 : 0;
            if (chart.line) {
                const char mark=chart.line[step%32];
                if (mark!='.') {
                    const int part=writtenPart(mark);
                    const bool strong=mark>='A' && mark<='Z';
                    if (!strong && i%4 && -pad.density>=removeAt) continue;
                    // Phrase-long dynamics retain the same accent cycle on repeats.
                    const int swell=bar%4==2 ? 4 : bar%4==3 ? -2 : 0;
                    const int touch=strong ? 3 : -player.range-(i%2 ? 6:0);
                    notes.push_back({tick,part,energy+touch+swell+(strong ? 0:shade),45,false});
                } else if (((grooveDice(step,5,110)<room && -pad.density<removeAt) ||
                            pad.density>=rank*2) &&
                           (g!=12 || !((kicks|snares)&bit))) {
                    notes.push_back({tick,3,energy-player.range-15+shade,35,false});
                }
                continue;
            }
            const bool stock=(i%2==0 || bar%2) &&
                grooveDice(step,5,110)<room+depth(pulseVoice)/4;
            const bool added=!(pulse&bit);
            if (added && !stock && pad.density<rank) continue;
            if (i%4 && -pad.density>=removeAt && (added || (pulse&0x1111) || i%2)) continue;
            int part=timekeeper(s,chart,player,grooveDice,bar,i,plain);
            if(i==14 && bar%2 && part==3 && response(step,87,100)<depth(hat)) part=2;
            const int dynamics=handLevel(s,chart,player,bar,i,accent,added,part);
            const int fade=added && !stock ? max(0,16-(pad.density-rank)) : 0;
            notes.push_back({tick,part,energy-5+dynamics+shade-fade,45,false});
        }
        const bool crashAhead=bar+1==bars ? history.crashAhead : rules.after && !muted(s,5);
        if (width) makeFill(notes,s,bar,strength,detail,start,energy,fillDice,family,motion,crashAhead);
        std::stable_sort(notes.begin(),notes.end(),[](const auto& a,const auto& b){
            return a.time==b.time ? a.priority>b.priority : a.time<b.time;
        });
        std::array<int,DRVoiceCount> previous;
        previous.fill(-1000);
        int time=-1, occupied=0;
        for(size_t index=0;index<notes.size();++index) {
            auto n=notes[index];
            int voice=mappedPart(s,n.part);
            if (muted(s,voice)) continue;
            if (time!=n.time) { time=n.time; occupied=0; }
            if (occupied&(1<<voice)) continue;
            if (n.part==4 && (occupied&(1<<2))) continue;
            // During fast rolls, use both hands for the lead-in.
            const int limbPart=g==12 && n.part==0 ? 9 : n.part;
            // An ornament cannot steal the hand needed for its main stroke.
            // Simulate the recovery window on the stack before accepting it.
            const auto before=limbs;
            int hand=limbs.claim({base+n.time,limbPart,n.power,n.priority,n.fill},bpm,f.mode,player);
            if (hand<0 && n.part==4 && !muted(s,3)) {
                // The other foot can be playing a kick. Use a closed hand
                // stroke instead of dropping the written pulse.
                n.part=voice=3;
                hand=limbs.claim({base+n.time,3,n.power,n.priority,n.fill},bpm,f.mode,player);
            }
            if (hand<0) continue;
            if (n.priority==48 && f.mode!=3) {
                auto probe=limbs;
                bool fits=true;
                for(size_t j=index+1;j<notes.size() && notes[j].time<=n.time+180;++j) {
                    auto hit=notes[j];
                    if(hit.priority<72 || hit.part==0 || muted(s,mappedPart(s,hit.part))) continue;
                    hit.time+=base;
                    if (probe.claim(hit,bpm,f.mode,player)<0) { fits=false; break; }
                }
                if (!fits) { limbs=before; continue; }
            }
            occupied |= 1<<voice;
            const bool ghost=n.priority==35 && n.part<2;
            const auto dice=n.fill ? fillDice : draw(ghost ? 15:voice);
            const int driftA=dice(bar,33,11)-5;
            const int driftB=dice(bar+1,33,11)-5;
            const int drift=n.fill ? 0 : driftA+(driftB-driftA)*n.time/DRBarTicks;
            const int limbBias=n.part==0 ? -3 : (n.part==1 ? player.snap:1);
            // A roll or blast moves as one gesture. Share a beat's drift across
            // the limbs and leave only a small independent timing residual.
            const int common=dice(base+n.time/960,66,13)-6;
            const int jitter=common+(dice(base+n.time,70+n.part,19)-9)/(n.fill || g==7 ? 3:2);
            // The hand anticipates a build and relaxes after the last roll.
            const int push=n.fill && big ? -(n.time-start*240)*6/(width*240) :
                           n.fill && motion==Exit::release ? 4 : 0;
            const int feel=(player.pocket+limbBias+jitter+drift+push)*c[0]/100;
            const int shift=(feel-f.pocket*18/100)*min(180,bpm)/120;
            int adjusted=n.time==0 ? 0 : n.time+std::clamp(shift,-20,20);
            adjusted=std::clamp(adjusted,0,DRBarTicks-73);
            const int gap=adjusted-previous[voice];
            if (gap<20) continue;
            previous[voice]=adjusted;
            const int weakness=(hand==1 || hand==3) ? player.left:0;
            const int fatigue=gap<165 ? 8 : 0;
            const int touch=dice(base+n.time,100+n.part,23)-11-weakness-fatigue;
            // Lead with the back half of the bar. Carry maintains the groove
            // and lifts the timekeeping hand on the upbeat into the repeat.
            const int arc=motion==Exit::build ? 9 : motion==Exit::release ? -11 : 0;
            const int lead=strength && n.priority<100 ? max(0,n.time-1440)*arc/2400 : 0;
            const int carry=motion==Exit::carry && n.time>=2880 && n.priority==45 ?
                (c[2]*12+50)/100 : 0;
            const bool land=bar==0 && n.time<960 && n.priority<100 && !n.fill;
            const int arrival=land ? (history.arrival==Exit::build ? (n.time==0 ? 6:2) :
                history.arrival==Exit::release ? -6:0) : 0;
            const int intensity=ghost ? min(depth(voice),depth(15)):depth(voice);
            const int change=n.fill || n.priority==100 ? 0 :
                (response(base+n.time,voice+90,21)-10+(bar%2 ? 4:-2))*intensity/100;
            const int raw=n.power+touch*c[0]/100+lead+carry+arrival+change;
            const int velocity=std::clamp(n.fill ? phraseVelocity(raw) : raw,1,127);
            out.hits.push_back({out.length+base+adjusted,voice,velocity});
            if (n.fill) ending=true;
        }
        if (ending) history.last=family;
    }
    history.arrival=ending ? exitMode : Exit::normal;
    out.length+=bars*DRBarTicks;
    return ending;
}
