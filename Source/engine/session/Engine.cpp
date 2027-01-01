#include "Engine.h"
#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <vector>

struct DRScore {
    std::vector<DRHit> hits;
    std::optional<DRHit> wrap;
    std::vector<DrumEvent> events;
    std::vector<uint8_t> midi;
    int length = 0;
};

namespace {
using std::min;
using std::max;
constexpr int stepTicks = DRBarTicks / 16;
constexpr int ppq = DRBarTicks / 4;
constexpr int midpoint = 34, shortCycle = 70;
#include "Catalog.hpp"

const PatternScore* lookup(int g,int d,int p) {
    if (g<0 || g>=13 || d<0 || d>=3 || p<0 || p>=30) return nullptr;
    return &scoreFor(g,d,p);
}

// A position-specific draw isolates edits from other instruments and bars.
struct Draw {
    uint32_t key;
    int operator()(uint32_t step, uint32_t lane, uint32_t limit) const noexcept {
        auto x = key + step * 0x9e3779b9u + lane * 0x85ebca6bu;
        x = (x ^ (x >> 16)) * 0x7feb352du;
        x = (x ^ (x >> 15)) * 0x846ca68bu;
        return (x ^ (x >> 16)) % limit;
    }
};

bool valid(const DRSlot& slot) {
    return slot.feel.mode >= 1 && slot.feel.mode <= 3
        && slot.feel.family >= 0 && slot.feel.family <= 18
        && slot.genre >= 0 && slot.genre < 13 && slot.player >= 0 && slot.player < 3
        && slot.pattern >= 0 && slot.pattern < 30
        && std::ranges::all_of(slot.controls, [](int v){ return v >= 0 && v <= 100; });
}
bool muted(const DRSlot& slot, int part) { return (slot.mute & (1u << part)) != 0; }

// The written performance is the neutral position, including on charts
// that start unusually quiet or dense. Both axes can reach their full range.
struct PadResponse {
    int home[7]{};
    int density, energy, touch;
    explicit PadResponse(const DRSlot& slot) {
        drDefaults(slot.genre,slot.player,slot.pattern,home);
        const int dx=slot.controls[5]-home[5];
        density=dx*100/max(1,dx<0 ? home[5] : 100-home[5]);
        const int dy=slot.controls[6]-home[6];
        const int stock=57+home[6]*3/5;
        touch=dy*(dy<0 ? stock-38 : 116-stock)/max(1,dy<0 ? home[6] : 100-home[6]);
        energy=stock+touch;
    }
};

std::optional<DRHit> crash(const DRSlot& slot, int tick) {
    if (muted(slot,5)) return {};
    return DRHit{tick,5,PadResponse(slot).energy+11};
}

int strengthAt(int amount, int remainingBars, bool lift) {
    if (!amount) return 0;
    if (!remainingBars) return lift ? min(100, amount+min(35,amount*2)) : amount;
    if (remainingBars % 4 == 0) return max(0,amount-midpoint);
    if (remainingBars % 2 == 0) return max(0,amount-shortCycle);
    return 0;
}

// Values 1..5 match Transition in Groove.swift. Resolve AUTO once per row.
enum class Exit { normal, carry, build, release, stop, straight };
Exit planExit(const DRSlot* bank,const DRSection* sections,size_t i,size_t count) {
    const auto& here = sections[i];
    if (here.transition) return static_cast<Exit>(here.transition);
    if (i+1 == count) return Exit::normal;
    const auto& next = sections[i+1];
    if (!here.chorus && next.chorus) return Exit::build;
    if (here.chorus && !next.chorus) return Exit::release;
    if (here.slot == next.slot) return Exit::carry;
    const int change=bank[next.slot].controls[6]-bank[here.slot].controls[6];
    if (change>=18) return Exit::build;
    if (change<=-18) return Exit::release;
    return Exit::normal;
}

#include "Players.hpp"

bool phrase(DRScore& out,const DRSlot& s,int bars,Exit motion,DRRules rules,bool entry,History& history,uint32_t visit=0) {
    const auto begin=out.hits.size();
    const bool ending=livePhrase(out,s,bars,motion,rules,entry,visit,history);
    std::sort(out.hits.begin()+begin,out.hits.end(),[](const auto& a,const auto& b) {
        return a.tick==b.tick ? a.part<b.part : a.tick<b.tick;
    });
    return ending;
}

// The C bridge never owns the input arrays. Each score owns its output storage.
void mapEvents(DRScore& score,std::span<const DRVoice> kit,bool live) {
    auto& out = score.events;
    out.clear();
    out.reserve(score.hits.size()*2+2);
    auto append = [&](DRHit h,uint8_t conditional) {
        const auto& voice = kit[h.part];
        const auto v = drVelocity(h.velocity,voice);
        if (!v) return;
        const auto note = uint8_t(voice.note);
        out.push_back({h.tick,144,note,uint8_t(v),conditional});
        out.push_back({h.tick+72,128,note,0,conditional});
    };
    for (auto h : score.hits) append(h,0);
    // Release grace notes before a same-pitch reattack (flam or drag).
    std::array<int,128> lastOff;
    lastOff.fill(-1);
    for (size_t i=0;i<out.size();i+=2) {
        auto& index=lastOff[out[i].note];
        if (index>=0 && out[index].tick>out[i].tick && out[index].tick-72<out[i].tick)
            out[index].tick=out[i].tick;
        index=int(i+1);
    }
    if (live && score.wrap) append(*score.wrap,1);
    std::stable_sort(out.begin(),out.end(),[](const DrumEvent& a,const DrumEvent& b){
        return a.tick == b.tick ? a.status < b.status : a.tick < b.tick;
    });
}

void encodeMidi(DRScore& score) {
    auto& data = score.midi;
    data = {'M','T','h','d',0,0,0,6,0,0,0,1,uint8_t(ppq>>8),uint8_t(ppq),
            'M','T','r','k',0,0,0,0};
    data.reserve(26+score.events.size()*5);
    int previous = 0;
    auto delta = [&](int tick) {
        auto value = uint32_t(tick-previous);
        previous = tick;
        std::array<uint8_t,5> bytes{};
        auto pos = bytes.end();
        *--pos = value & 127;
        while ((value >>= 7)) *--pos = 128 | (value & 127);
        data.insert(data.end(),pos,bytes.end());
    };
    for (auto e : score.events) {
        delta(e.tick);
        data.insert(data.end(),{e.status,e.note,e.value});
    }
    delta(score.length);
    data.insert(data.end(),{255,47,0});
    const auto length = uint32_t(data.size()-22);
    for (int i=0;i<4;++i) data[18+i] = uint8_t(length >> (24-8*i));
}
} // namespace

const char* drTitle(int g,int d,int p) {
    const auto* chart = lookup(g,d,p);
    return chart ? chart->name : "";
}
const char* drInfo(int g,int d,int p) {
    const auto* chart = lookup(g,d,p);
    return chart ? chart->info : "";
}
#ifdef DR_TEST
bool drUsesToms(int g,int d,int p) {
    const auto* chart = lookup(g,d,p);
    return chart && chart->hand=='t';
}
#endif

void drDefaults(int g,int d,int pattern,int* controls) {
    constexpr int swing[] = {3,0,12,19,6,8,10,0,2,14,1,5,6};
    constexpr int power[] = {67,85,55,50,60,66,72,91,79,54,82,72,67};
    const auto* chart = lookup(g,d,pattern);
    if (!controls || !chart) return;
    const auto h = chart->hand;
    const auto role = chart->role;
    const bool peak = role=='c' || role=='d';
    const bool sparse = h=='s' || role=='i';
    const bool build = role=='p';
    const bool rapid = h=='f' || h=='m';
    using Values = std::array<int,7>;
    const auto defaults = g == 7 ? Values{14+d*3,0,build ? 58 : peak ? 38 : 26,
            peak ? 64 : 46,h=='b' ? 0 : 9,36,peak ? 88 : 78}
        : g == 12 ? Values{26+d*3,d==1 ? 16 : 0,build ? 48 : 28,
            peak ? 50 : 34,0,34,d==2 ? 81 : 68}
        : g == 0 && pattern == 0 ? Values{18,0,0,32,0,36,67}
        : Values{(g>=9 ? 6 : 19)+(h=='h' ? 9 : d*2),
                 rapid ? 0 : swing[g]+(h=='h' ? 10 : 0),
                 sparse ? 18 : build ? 68 : peak ? 54 : 36,
                 sparse ? 20 : peak || build ? 58 : 34,
                 sparse ? 0 : rapid ? 10 : h=='p' ? 32 : 14+d*4,
                 sparse ? 22 : peak ? 53 : h=='p' ? 46 : 37,
                 power[g]+(peak ? 6 : sparse ? -10 : 0)};
    std::copy(defaults.begin(),defaults.end(),controls);
    // Barroom Shuffle and Porch Swing need a long-short eighth pair.
    if (g==0 && d==0 && (pattern==19 || pattern==20)) controls[1]=pattern==19 ? 70:52;
    if (g==4 && (h=='m' || h=='f')) { controls[4]=6; controls[5]=34; }
    if (g==6 && h=='s') { controls[4]=4; controls[2]=12; }
    if (g==8 && h=='t') { controls[2]=48; controls[3]=51; }
    if (g==10) { controls[0]=4; controls[1]=0; controls[4]=5; }
    if (g==7 && (chart->snares[0]==0xaaaa || chart->snares[0]==0x5555)) controls[4]=0;
}
bool drEighths(int g) { return g!=4 && g!=7 && g!=10; }
int drDelay(int amount,bool eighths,int cell) {
    constexpr int multipliers[] = {0,1,2,1};
    return amount*11/10 * (eighths ? multipliers[cell&3] : (cell&1));
}
int drCell(int amount,bool eighths,int tick) {
    const int t = tick%DRBarTicks;
    const int candidate = min(15,(t+20)/stepTicks);
    return candidate > 0 && t < candidate*stepTicks+drDelay(amount,eighths,candidate)-20
        ? candidate-1 : candidate;
}
int drCadence(int amount,int bars) {
    return amount>shortCycle ? 2 : (amount>midpoint ? 4 : bars);
}
int drVelocity(int v,DRVoice voice) {
    return voice.level == 0 ? 0 : min(voice.high,max(voice.low,v*voice.level/100));
}
uint32_t drRegenerate(uint32_t previous) try {
    std::random_device source;
    auto next = uint32_t(source());
    return next && next != previous ? next : (previous == UINT32_MAX ? 1u : previous+1);
} catch (...) { return previous == UINT32_MAX ? 1u : previous+1; }
void drSetControls(DRSlot* slot,const int* controls) {
    std::copy_n(controls,7,slot->controls);
}
void drEdit(DRSlot* slot,int index,bool on) {
    if (index>=0 && index<256) slot->edits[index] = on ? 1 : -1;
}

void drLane(DRSlot* s,int i,uint32_t seed,bool locked) {
    if(i<0 || i>=16) return;
    s->lane[i]=seed;
    if(locked) s->held|=1u<<i;
}

// Bake a four-pass form off the audio thread. Each pass uses exactly the
// same generator as freeze/export, including loop-only crash handling.
DRScore* drCycle(const DRSlot* s,int bars) try {
    if(!s || !valid(*s) || (bars!=4 && bars!=8)) return nullptr;
    auto cycle=std::make_unique<DRScore>();
    for(int i=0;i<4;++i) {
        DRSlot part=*s;
        part.phase=i;
        std::unique_ptr<DRScore> take(drPattern(&part,bars,false));
        if(!take) return nullptr;
        if(take->wrap) {
            if(i==0) cycle->wrap=take->wrap;
            else {
                auto accent=*take->wrap;
                accent.tick=cycle->length;
                cycle->hits.push_back(accent);
            }
        }
        for(auto h:take->hits) {
            h.tick+=cycle->length;
            cycle->hits.push_back(h);
        }
        cycle->length+=take->length;
    }
    return cycle.release();
} catch (...) { return nullptr; }

DRScore* drPattern(const DRSlot* slot,int bars,bool lift) try {
    if (!slot || !valid(*slot) || (bars!=4 && bars!=8)) return nullptr;
    auto score = std::make_unique<DRScore>();
    score->hits.reserve(bars*32);
    const auto rules = slot->crashes;
    History history;
    history.crashAhead=(rules.start || rules.after) && !muted(*slot,5);
    const bool ending = phrase(*score,*slot,bars,lift ? Exit::build : Exit::normal,rules,rules.start,history);
    if (!rules.start && rules.after && ending) score->wrap = crash(*slot,0);
    return score.release();
} catch (...) { return nullptr; }

DRScore* drSong(const DRSlot* slots,size_t slotCount,const DRSection* sections,size_t count,DRRules rules) try {
    if (!slots || !sections || !count || slotCount != DRSlotCount ||
        count > size_t(INT32_MAX)/(8*DRBarTicks)) return nullptr;
    auto score = std::make_unique<DRScore>();
    score->hits.reserve(count*128);
    // Validate all references before reading the next section.
    for (const auto& section : std::span<const DRSection>(sections,count)) {
        if (section.slot<0 || size_t(section.slot)>=slotCount ||
            section.transition<0 || section.transition>5 ||
            (section.bars!=4 && section.bars!=8) || !valid(slots[section.slot])) return nullptr;
    }
    History history;
    std::array<uint32_t,DRSlotCount> visits{};
    // Use the same entry logic to orchestrate the preceding fill. The
    // prediction is only consulted when that fill includes a cymbal.
    const auto entryAt = [&](size_t i,bool afterFill) {
        const auto& section=sections[i];
        if (section.entry) return section.entry>0;
        const bool changed=i && sections[i-1].slot!=section.slot;
        const bool chorus=section.chorus && (!i || !sections[i-1].chorus);
        return (!i && rules.start) || (changed && rules.change)
            || (rules.after && afterFill) || (rules.chorus && chorus);
    };
    bool ending = false, firstCrash = false;
    for (size_t i=0;i<count;++i) {
        const auto& section = sections[i];
        const auto motion = planExit(slots,sections,i,count);
        const bool entry=entryAt(i,ending);
        const size_t next=(i+1)%count;
        history.crashAhead=entryAt(next,true) && !muted(slots[sections[next].slot],5);
        if (!i) firstCrash = entry;
        ending = phrase(*score,slots[section.slot],section.bars,motion,rules,entry,history,
                        visits[section.slot]++);
    }
    if (!firstCrash && sections[0].entry>=0 && ending && rules.after)
        score->wrap = crash(slots[sections[0].slot],0);
    return score.release();
} catch (...) { return nullptr; }

void drRelease(DRScore* score) { delete score; }
int drLength(const DRScore* score) { return score->length; }
const DRHit* drHits(const DRScore* score,size_t* count) {
    *count = score->hits.size();
    return score->hits.data();
}
bool drLoopHit(const DRScore* score,DRHit* hit) {
    if (!score->wrap) return false;
    *hit = *score->wrap;
    return true;
}
const DrumEvent* drEvents(DRScore* score,const DRVoice* kit,size_t voices,size_t* count) try {
    *count = 0;
    if (!kit || voices != DRVoiceCount) return nullptr;
    mapEvents(*score,{kit,voices},true);
    *count = score->events.size();
    return score->events.data();
} catch (...) { return nullptr; }
const uint8_t* drMidi(DRScore* score,const DRVoice* kit,size_t voices,size_t* count) try {
    *count = 0;
    if (!kit || voices != DRVoiceCount) return nullptr;
    mapEvents(*score,{kit,voices},false);
    encodeMidi(*score);
    *count = score->midi.size();
    return score->midi.data();
} catch (...) { return nullptr; }

#ifdef DR_TEST
DRScore* drTestScore(const DRHit* hits,size_t count,int bars,const DRHit* loop) {
    auto score = std::make_unique<DRScore>();
    score->length = bars*DRBarTicks;
    if (count) score->hits.assign(hits,hits+count);
    if (loop) score->wrap = *loop;
    return score.release();
}
#endif
