#include "Types.h"
#include <algorithm>
#include <cmath>

namespace drm
{
extern const GenreDef kStandardRock, kIndieRock, kIndiePop, kPop, kBlackMetal, kDoomMetal,
                      kGrunge, kPostPunk, kSynthPop, kIndustrial, kEDM, kPercussion;

const GenreDef& genre (int i)
{
    static const GenreDef* const all[kNumGenres] = { &kStandardRock, &kIndieRock, &kIndiePop, &kPop, &kBlackMetal, &kDoomMetal,
                                                     &kGrunge, &kPostPunk, &kSynthPop, &kIndustrial, &kEDM, &kPercussion };
    return *all[i < 0 ? 0 : (i >= kNumGenres ? kNumGenres - 1 : i)];
}

const char* voiceName (int v)
{
    static const char* const n[NumVoices] = { "Kick", "Snare", "Rimshot", "Side Stick", "Closed Hat", "Half-Open Hat", "Open Hat", "Foot Hat",
        "Ride", "Ride Bell", "Crash", "Second Crash", "China", "Splash", "High Tom", "Mid Tom", "Low Tom", "Floor Tom",
        "Clap", "Tambourine", "Cowbell", "Shaker", "Every beat", "8th notes", "Off-beats", "16th notes" };
    return v >= 0 && v < NumVoices ? n[v] : "";
}
const char* pieceName (int p)
{
    static const char* const n[NumPieces] = { "Kick", "Snare", "Hats", "Cymbals", "Toms", "Perc" };
    return p >= 0 && p < NumPieces ? n[p] : "";
}
int pieceOf (int v)
{
    if (v == Kick) return PieceKick;
    if (v <= SideStick) return PieceSnare;
    if (v <= HatPedal) return PieceHats;
    if (v <= Splash) return PieceCymbals;
    if (v <= TomFloor) return PieceToms;
    return PiecePerc;
}

int basicVoice (int b)
{
    static const int v[kBasics] = { Kick, Snare, HatClosed, HatOpen, Ride, Crash1, TomHi, TomMid, TomFloor };
    return v[b];
}
const char* basicName (int b) { return voiceName (basicVoice (b)); }

const RoleTable& roles()
{
    static constexpr RoleTable r {{
        { "Nothing yet", -1, false, "" },
        { "Side stick parts", SideStick, false, "side stick,sidestick,cross,x-stick,xstick,stick" },
        { "Rimshots", Rim, false, "rim" },
        { "Half-open hats", HatHalf, false, "half,loose" },
        { "Foot hats", HatPedal, false, "foot,pedal" },
        { "Ride bell parts", RideBell, false, "bell" },
        { "Second crash", Crash2, false, "crash" },
        { "China parts", China, false, "china" },
        { "Splashes", Splash, false, "splash" },
        { "Low tom parts", TomLow, false, "tom" },
        { "Clap parts", Clap, false, "clap,snap" },
        { "Tambourine parts", Tamb, false, "tamb" },
        { "Cowbell parts", Cowbell, false, "cowbell,cow,block,metal,clank" },
        { "Shaker parts", Shaker, false, "shak,maraca,cabasa,egg" },
        { "Along with the kick", Kick, true, "kick,sub,808,boom,layer" },
        { "Along with the snare", Snare, true, "snare,noise" },
        { "Along with the crash", Crash1, true, "impact,gong" },
        { "Every beat", PulseBeat, false, "click,tick" },
        { "8th notes", Pulse8, false, "" },
        { "Off-beats", PulseOff, false, "" },
        { "16th notes", Pulse16, false, "" },
        { "Perc low", TomFloor, false, "dum,doum,dong,low,bass,frame drum,bodhran,darbuka,doumbek,janggu,djembe" },
        { "Perc open", TomHi, false, "open,high,conga,bongo,chae" },
        { "Perc rim", SideStick, false, "rim,slap,tek,tak,hoop" },
        { "Perc time", Shaker, false, "riq,jingle" }
    }};
    return r;
}
// A percussion player uses the same four gestures on different instruments.
// Unmapped gestures retain their original kit voice and its normal stand-in.
int routedVoice (const KitView& kit, const Note& n)
{
    if (! n.percussionLayer && ! n.percussionPart) return n.voice;
    int role;
    switch (n.voice)
    {
        case Kick: case TomFloor: case TomLow: role = PercLow; break;
        case TomHi: case TomMid: role = PercOpen; break;
        case Snare: case Rim: case SideStick: role = PercRim; break;
        case HatClosed: case HatHalf: case HatOpen: case HatPedal: role = PercTime; break;
        default: return n.voice;
    }
    for (const auto& x : kit.extras)
        if (x.role == role && x.note >= 0 && x.note <= 127) return NumVoices + (role - PercLow);
    return n.voice;
}

int guessRole (const std::string& name)
{
    std::string n; for (char c : name) n += (char) (c >= 'A' && c <= 'Z' ? c + 32 : c);
    // A named articulation wins over the instrument family. Preserve kit
    // meanings such as "rimshot" and "low tom" outside hand percussion.
    auto has = [&] (const char* token) { return n.find (token) != std::string::npos; };
    if (has ("perc") || has ("darbuka") || has ("doumbek") || has ("frame drum") || has ("bodhran")
        || has ("janggu") || has ("djembe") || has ("conga") || has ("bongo") || has ("hand drum"))
    {
        if (has ("rim") || has ("slap") || has ("tek") || has ("tak") || has ("hoop")) return PercRim;
        if (has ("time") || has ("jingle") || has ("riq")) return PercTime;
        if (has ("open") || has ("high") || has ("chae")) return PercOpen;
        if (has ("low") || has ("bass") || has ("dum") || has ("doum") || has ("dong")) return PercLow;
        if (has ("conga") || has ("bongo")) return PercOpen;
        if (! has ("perc")) return PercLow;
    }
    if (n == "dum" || n == "doum" || n == "dong") return PercLow;
    if (n == "tek" || n == "tak" || n == "slap") return PercRim;
    if (n == "riq") return PercTime;
    for (int i = 1; i < PercLow; ++i)
    {
        const std::string h = roles()[(size_t) i].hint;
        for (size_t a = 0; a < h.size();)
        {
            size_t b = h.find (',', a); if (b == std::string::npos) b = h.size();
            const std::string word = h.substr (a, b - a);
            // "cowbell" must not be taken for a ride bell
            if (! word.empty() && n.find (word) != std::string::npos && ! (word == "bell" && n.find ("cow") != std::string::npos)) return i;
            a = b + 1;
        }
    }
    return 0;
}

KitView viewOf (const Kit& k)
{
    KitView v;
    for (int i = 0; i < kBasics; ++i) { v.notes[(size_t) i] = (int16_t) k.notes[(size_t) i]; v.trims[(size_t) i] = (int8_t) k.trims[(size_t) i]; }
    for (int i = 0; i < kExtras; ++i)
        if (const auto& x = k.extras[(size_t) i]; x.on && x.role > 0 && x.role < RoleCount && x.note >= 0 && x.note < 128) { v.extras[(size_t) i] = { (int16_t) x.note, (int8_t) x.role }; v.trims[(size_t) (kBasics + i)] = (int8_t) x.trim; }
    v.channel = k.channel; v.velMin = k.velMin; v.velMax = k.velMax;
    return v;
}

int trimmed (int vel, int trim)
{
    if (trim == 0 || vel <= 0) return vel;
    const float v = (float) vel / 127.0f, t = (float) trim / (float) kTrimMax;
    const float out = t > 0 ? std::pow (v, 1.0f / (1.0f + 0.9f * t)) : v * (1.0f + 0.65f * t);
    return std::max (1, std::min (127, (int) std::lround (out * 127.0f)));
}

float foldLevel (int v)
{
    switch (v)
    {
        case SideStick: return 0.62f;  case HatHalf: return 0.93f;  case HatPedal: return 0.62f;  case Splash: return 0.72f;
        case China: return 0.96f;      case Clap: return 0.90f;     case Tamb: case Cowbell: case Shaker: return 0.80f;
        default: return 1.0f;
    }
}
} // namespace drm
