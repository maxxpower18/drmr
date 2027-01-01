#include "Player.h"
#include "Performer.h"
#include "Ensemble.h"
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <array>
#include <map>
#include <tuple>
using namespace drm;
static int failures;
void check(bool ok,const char* title){
    std::printf("%s  %s\n",ok?"PASS":"FAIL",title);
    failures+=!ok;
}
auto hit(int voice){
    auto a=std::make_unique<SlotAudio>();
    a->main.lengthBeats=4;
    a->main.notes.push_back({0,0,(uint8_t)voice,100});
    return a;
}
struct Test {
    Player p;
    Host h{true};
    std::vector<MidiOut> out;
    void step(double beat,std::vector<MidiIn> input={},int block=256){
        h.ppq=beat;
        p.process(h,block,input,out);
    }
    int ons(){
        int n=0;
        for(auto e:out) if(e.velocity){std::printf("  beat %.4f note %d velocity %d\n",h.ppq,e.note,e.velocity);++n;}
        return n;
    }
};
// plays a slot through the real player and returns every audible hit as (beat, note, velocity)
// block: samples per block (64, 256 or 1024). A last block reaching past the audible end is
// filtered by that end, so the hit list never extends beyond `beats`.
std::vector<std::tuple<double,int,int>> audible(const Slot& s,double beats,int block=256){
    Test t;
    auto a=std::make_unique<SlotAudio>();
    a->main=perform(s,8);
    a->fill=performFills(s);
    t.p.setSlot(0,std::move(a));
    std::vector<std::tuple<double,int,int>> on;
    for(int i=0;t.h.ppq<beats-1e-9;++i){
        t.step(i*block/24000.0,{},block);
        for(auto& e:t.out) if(e.velocity){
            const double at=t.h.ppq+e.sample/24000.0;
            if(at<beats-1e-9) on.emplace_back(at,e.note,e.velocity);
        }
    }
    return on;
}
// hits of one written lane as (beat, ms, voice, velocity), primary drummer only
std::vector<std::tuple<double,float,int,int>> laneHits(const Performance& p,int lane){
    std::vector<std::tuple<double,float,int,int>> h;
    for(const auto& n:p.notes) if(!n.percussionLayer && laneOf(n)==lane) h.emplace_back(n.beat,n.ms,n.voice,n.vel);
    return h;
}
std::vector<std::tuple<double,float,int,int>> pinHits(const Slot& s,int lane){
    std::vector<std::tuple<double,float,int,int>> h;
    for(const auto& n:s.lanes[(size_t) lane].frozen) h.emplace_back(n.beat,n.ms,n.voice,n.vel);
    return h;
}
bool hitAt(const Performance& p,double beat,int voice){
    for(const auto& n:p.notes) if(!n.percussionLayer && n.voice==voice && std::abs(n.beat-beat)<1e-6) return true;
    return false;
}
int velAt(const Performance& p,double beat,int voice){
    for(const auto& n:p.notes) if(!n.percussionLayer && n.voice==voice && std::abs(n.beat-beat)<1e-6) return n.vel;
    return -1;
}
int hitsIn(const Performance& p,double from,double to,int voice){
    int n=0;
    for(const auto& x:p.notes) if(!x.percussionLayer && x.voice==voice && x.beat>=from-1e-6 && x.beat<to-1e-6) ++n;
    return n;
}
struct LCG {
    uint32_t s;
    explicit LCG(uint32_t seed):s(seed){}
    int next(){ s=s*1664525u+1013904223u; return (int)(s>>17)&0x7fff; }
    float next01(){ return float((uint32_t) next()%10001)/10001.0f; }
};
int main(){
    {
        Test t;
        Slot s; s.mutes=255; s.crash=false;
        auto a=std::make_unique<SlotAudio>();
        a->mutes=s.mutes; a->crash=s.crash;
        a->main=perform(s); a->fill=performFills(s,120);
        t.p.setSlot(0,std::move(a)); t.p.requestFill=true;
        int n=0;
        for(int i=0;i<=375;i++){ t.step(i*256/24000.0); n+=t.ons(); }
        check(!n,"Manual fill respects all mutes and Crash after fill Off");
    }
    {
        Test t;
        t.p.setSlot(0,hit(Kick));
        auto song=hit(Snare); song->marks.push_back({0,0});
        t.p.setSong(std::move(song)); t.p.songOn=true;
        t.step(1); t.p.allNotesOff(); t.step(1+256/24000.0);
        t.step(0); int n=t.ons();
        check(n==1 && t.out.front().note==viewOf(Kit()).notes[1],"First block after panic and rewind plays song snare");
    }
    {
        Test t;
        auto a=hit(Kick); a->fill=hit(Snare)->main;
        t.p.setSlot(0,std::move(a));
        t.step(1,{{0,48+Player::kFillOffset,100,true,1}});
        t.h.playing=false; t.step(1.1);
        t.h.playing=true; t.step(0); int n=t.ons();
        check(n==1 && t.out.front().note==viewOf(Kit()).notes[0],"Transport stop without fill key-up clears held fill");
    }
    {
        Test t;
        t.p.setSlot(0,hit(Kick));
        t.p.allNotesOff();
        t.step(0,{{0,48,100,true,1}});
        check(t.ons()==0,"Panic suppresses a slot trigger queued earlier in the same block");
    }
    for (int block : {64, 256, 1024})
    {
        Test t;
        t.p.setSlot(0,hit(Kick));
        auto song=std::make_unique<SlotAudio>();
        song->main.lengthBeats=4;
        song->marks.push_back({0,0});
        t.p.setSong(std::move(song));
        t.p.songOn=true;
        t.p.process(t.h,block,{},t.out);
        check(t.ons()==0,"Silent arrangement never falls through to a slot");
        t.p.songOn=false;
        t.p.process(t.h,block,{{0,30,90,true,1}},t.out);
        t.h.ppq+=block/24000.0;
        t.p.process(t.h,block,{},t.out,true);
        check(std::any_of(t.out.begin(),t.out.end(),[](auto e){return e.note==30 && !e.velocity && !e.sample;}),
              "Controller boundary releases passed note at segment start");
        t.h.ppq+=block/24000.0;
        t.p.process(t.h,block,{{1,48,90,true,1}},t.out);
        check(t.p.playingSlot==0,"Later trigger resumes playback");
    }
    {
        Test t;
        auto song=hit(Kick);
        song->main.notes.push_back({1,0,Snare,100});
        t.p.setSong(std::move(song));
        t.h.playing=false;
        t.p.previewSong=true;
        t.p.previewEnd=1;
        t.p.preview=true;
        int attacks=0;
        for(int i=0;i<100;++i) { t.step(0); attacks+=t.ons(); }
        check(!t.p.preview && attacks==1,"Transition stops exactly before the next boundary");
    }
    {
        Slot s;
        s.evolve=true;
        s.locks=1<<Slot::PartKick;
        const auto a=perform(s,32), b=perform(s,32);
        bool varied=false, locked=true, stable=a.notes.size()==b.notes.size();
        const size_t half=a.notes.size()/2;
        for(size_t i=0;i<half;++i)
        {
            const auto x=a.notes[i], y=a.notes[i+half];
            const bool diff=x.vel!=y.vel || x.ms!=y.ms;
            if(x.voice==Kick) locked &= !diff;
            else varied |= diff;
            stable &= b.notes[i+half].vel==y.vel && b.notes[i+half].ms==y.ms;
        }
        check(stable && varied && locked && a.lengthBeats==128,"Alternate cycle varies deterministically and respects kick lock");
    }
    for(Meter m : {Meter{4,4},Meter{3,4},Meter{6,8},Meter{12,8}})
    {
        auto clip=hit(Kick)->main;
        clip.notes.push_back({0,0,Kick,90});
        clip.notes.push_back({2,0,Snare,90});
        adaptMeter(clip,m);
        const auto bytes=midiFile(clip,1,120,viewOf(Kit()),"test",m);
        size_t pos=22;
        int tick=0, attacks=0, releases=0, firstOff=-1;
        bool signature=false;
        auto var=[&]{
            int x=0;
            while(pos<bytes.size()){
                const auto v=bytes[pos++];
                x=x*128+(v&127);
                if(v<128)break;
            }
            return x;
        };
        while(pos+1<bytes.size())
        {
            tick+=var();
            const auto status=bytes.at(pos++);
            if(status==255)
            {
                const auto kind=bytes.at(pos++);
                const auto len=var();
                if(kind==0x58)signature=bytes.at(pos)==m.numerator && (1<<bytes.at(pos+1))==m.denominator;
                pos+=len;
            }
            else
            {
                if((status&0xf0)==0x90)++attacks;
                else {++releases;if(firstOff<0)firstOff=tick;}
                pos+=2;
            }
        }
        check(signature && tick==3840*m.scale() && attacks==2 && releases==2 && firstOff==134,
              "SMF meter, bar length, 70ms gate and duplicate suppression");
    }
    {
        // the percussion layer rides the real-time player: extra audible hits, groove untouched.
        // All three players and modes on the same default slot, played in 64, 256 and 1024
        // sample blocks.
        Slot base; base.name="Groove";
        for(int block : {64,256,1024})
        {
            const auto plain=audible(base,16,block);
            for(int player=0;player<ensemble::kPlayers;++player)
            for(int mode : {0,1,2})
            {
                Slot on=base; on.layer.enabled=true; on.layer.player=player; on.layer.mode=mode;
                Slot muted=on; muted.layer.muted=true;
                const auto layered=audible(on,16,block);
                const auto hushed=audible(muted,16,block);
                check(!layered.empty() && layered.size()>plain.size(),"Layer enabled adds audible percussion through the player");
                bool kept=true,said=false;
                for(const auto& e:plain)
                {
                    const bool found=std::any_of(layered.begin(),layered.end(),[&](const auto& x){
                        return std::get<1>(x)==std::get<1>(e) && std::get<2>(x)==std::get<2>(e)
                            && std::abs(std::get<0>(x)-std::get<0>(e))<1e-6; });
                    if(found) continue;
                    kept=false;         // every missing primary is logged, never just the first
                    if(!said){ said=true; std::printf("  block %d player %d mode %d, 'Enabling the layer does not move the groove in time' missing primaries:\n",block,player,mode); }
                    std::printf("    expected beat %.4f note %d velocity %d\n",std::get<0>(e),std::get<1>(e),std::get<2>(e));
                    bool near=false;
                    for(const auto& x:layered)
                        if(std::get<1>(x)==std::get<1>(e) && std::abs(std::get<0>(x)-std::get<0>(e))<=0.10)
                        {
                            near=true;
                            std::printf("      actual beat %.4f note %d velocity %d\n",std::get<0>(x),std::get<1>(x),std::get<2>(x));
                        }
                    if(!near) std::printf("      no same-note attack within 0.10 beats\n");
                }
                check(kept,"Enabling the layer does not move the groove in time");
                check(hushed==plain,"Muting the layer plays the plain groove");
                Slot solo=on; solo.layer.solo=true;
                const auto lone=audible(solo,16,block);
                // solo isolates the second percussionist: the primary groove (everything the plain
                // slot played) is gone, and the layer's strokes from the mixed version remain
                auto sameStroke=[](const std::tuple<double,int,int>& a,const std::tuple<double,int,int>& b){
                    return std::get<1>(a)==std::get<1>(b) && std::get<2>(a)==std::get<2>(b)
                        && std::abs(std::get<0>(a)-std::get<0>(b))<1e-6; };
                std::vector<std::tuple<double,int,int>> strokes;
                for(const auto& e:layered)
                    if(!std::any_of(plain.begin(),plain.end(),[&](const auto& x){return sameStroke(x,e);}))
                        strokes.push_back(e);
                bool primaryGone=true, strokesKept=true;
                for(const auto& e:plain)
                    primaryGone=primaryGone && !std::any_of(lone.begin(),lone.end(),[&](const auto& x){return sameStroke(x,e);});
                for(const auto& e:strokes)
                    strokesKept=strokesKept && std::any_of(lone.begin(),lone.end(),[&](const auto& x){return sameStroke(x,e);});
                check(!lone.empty() && strokesKept,"Soloing the layer keeps the mixed percussion audible");
                check(primaryGone,"Solo still plays the primary groove");
            }
        }
    }
    {
        // a layered slot stops cleanly: nothing left hanging
        Test t;
        Slot s; s.layer.enabled=true;
        auto a=std::make_unique<SlotAudio>();
        a->main=perform(s,8);
        a->fill=performFills(s);
        t.p.setSlot(0,std::move(a));
        for(int i=0;i<700;++i) t.step(i*256/24000.0);
        double end=t.h.ppq;
        t.h.playing=false;
        for(int i=0;i<64;++i) t.step(end+i*256/24000.0);   // let the 70 ms gates run out
        std::map<int,int> open;
        for(auto& e:t.out) open[e.note]+=e.velocity>0?1:-1;
        bool hung=false;
        for(auto& o:open) hung=hung||o.second!=0;
        check(!hung,"Layered slot leaves no note hanging");
    }
    {
        // a song carries its slots' layers through the player
        std::array<Slot,kNumSlots> b;
        for(int i=0;i<kNumSlots;++i){
            Slot s; s.genre=i%kNumGenres; s.drummer=i%3; s.pattern=i%15; s.name="Slot";
            s.layer.enabled=true;
            b[(size_t)i]=s;
        }
        Song song; song.sections={{3,8,Lead::Straight},{4,8,Lead::Straight}}; song.ending=Ending::None;
        auto a=std::make_unique<SlotAudio>();
        std::vector<SectionMark> marks;
        a->main=performSong(song,b,120,&marks);
        for(auto& x:marks) a->marks.push_back({x.beat,x.slot});
        Test t;
        t.p.setSong(std::move(a)); t.p.songOn=true;
        int n=0;
        for(int i=0;i<1500;++i){ t.step(i*256/24000.0); for(auto& e:t.out) n+=e.velocity>0; }
        check(n>20,"Layered song plays through the player");
    }
        auto same=[](const std::vector<Note>& x,const std::vector<Note>& y){
            if(x.size()!=y.size()) return false;
            for(size_t i=0;i<x.size();++i)
                if(x[i].beat!=y[i].beat||x[i].ms!=y[i].ms||x[i].voice!=y[i].voice||x[i].vel!=y[i].vel
                   ||x[i].alt!=y[i].alt||x[i].percussionLayer!=y[i].percussionLayer||x[i].protectedHit!=y[i].protectedHit)
                    return false;
            return true;
        };
    // ---------------------------------------------------------------- pins: exact hits that survive every change
    {
        Slot s;
        const auto one=perform(s,1);
        const auto before=laneHits(perform(s,4),0);
        check(!before.empty(),"The kick lane has hits worth pinning");
        {
            Slot t=s; t.take={7,0,0,0}; t.intensity=0.3f; t.feel=0.2f; t.evolve=true;
            check(laneHits(perform(t,4),0)!=before,"Take, intensity, feel and evolve reshape an unpinned lane");
        }
        pinLane(s,0,one);
        check(s.lanes[0].pinned && !s.lanes[0].frozen.empty(),"Pinning snapshots the lane");
        const auto frozen=pinHits(s,0);
        check(frozen==laneHits(one,0),"The snapshot keeps the exact beats, ms and velocities");
        const auto pinned4=laneHits(perform(s,4),0);
        bool head=pinned4.size()>=frozen.size();
        for(size_t i=0;head && i<frozen.size();++i) head=head && pinned4[i]==frozen[i];
        check(head,"The pinned lane replays its snapshot");
        LCG rng(20260131); bool stable=true;
        for(int i=0;i<100;++i)
        {
            Slot t=s;
            for(int& x:t.take) x=1+rng.next()%900;
            t.intensity=0.15f+0.7f*rng.next01();
            t.feel=0.1f+0.8f*rng.next01();
            t.evolve=(rng.next()&1)!=0;
            stable=stable && laneHits(perform(t,4),0)==pinned4;
        }
        check(stable,"A pinned kick survives 100 changes to take, intensity, feel and evolve exactly");
        s.lanes[0].pinned=false; s.lanes[0].frozen.clear(); s.lanes[0].pinLength=0;
        Slot loose=s; loose.take={7,0,0,0}; loose.intensity=0.3f; loose.feel=0.2f; loose.evolve=true;
        check(laneHits(perform(loose,4),0)!=pinned4,"Clearing the pin hands the lane back to the drummer");
        Slot muted=s; pinLane(muted,0,one); muted.mutes=1u<<PieceKick;
        const auto hushed=perform(muted,4);
        check(laneHits(hushed,0).empty(),"Muting the kick silences the pinned lane");
        Slot kept=s; pinLane(kept,0,one);
        check(laneHits(perform(kept,4),1)==laneHits(hushed,1),"Muting one pinned piece leaves the others alone");
        std::array<Slot,kNumSlots> bank; bank.fill(Slot{}); bank[0]=kept;
        Song song; song.sections={{.slot=0,.bars=2,.lead=Lead::Straight}};
        const auto sung=performSong(song,bank,120);
        std::vector<std::tuple<double,float,int,int>> part;
        for(const auto& h:laneHits(sung,0)) if(std::get<0>(h)<8.0) part.push_back(h);
        check(!part.empty() && part==laneHits(perform(kept,2),0),"The song's first part plays the pinned kick exactly");
    }
    // ---------------------------------------------------------------- manual step edits
    {
        Slot s;
        const auto base=perform(s,2);
        int kickStep=-1,emptyStep=-1;
        for(const auto& n:base.notes)
            if(!n.percussionLayer && n.voice==Kick && n.beat<4)
            {
                const int k=(int) std::lround(n.beat/0.25);
                if(kickStep<0 && k>=1 && k<=10) kickStep=k;
            }
        for(int k=0;k<16 && emptyStep<0;k+=2)
            if(!hitAt(base,(double)k*0.25,Kick) && !hitAt(base,4.0+(double)k*0.25,Kick)
                && !hitAt(base,(double)k*0.25,Snare) && !hitAt(base,4.0+(double)k*0.25,Snare)) emptyStep=k;
        check(kickStep>=0 && emptyStep>=0,"The groove has a kick step and a quiet step");
        const double at=(double) kickStep*0.25, again=at+4.0, gap=(double) emptyStep*0.25;
        { Slot r=s; r.lanes[0].steps[kickStep].velocity=0; const auto p=perform(r,2);
          check(!hitAt(p,at,Kick) && !hitAt(p,again,Kick),"A manual rest takes the step out in every bar"); }
        { Slot h=s; h.lanes[0].steps[kickStep].velocity=127; const auto p=perform(h,2);
          check(velAt(p,at,Kick)==127 && velAt(p,again,Kick)==127,"A manual velocity replaces the step"); }
        { Slot h=s; h.lanes[0].steps[emptyStep].velocity=100; const auto p=perform(h,2);
          check(velAt(p,gap,Kick)==100 && velAt(p,gap+4.0,Kick)==100,"A manual hit adds the step at its own velocity"); }
        { Slot v=s; v.lanes[1].steps[emptyStep].velocity=90; v.lanes[1].steps[emptyStep].voice=Rim; const auto p=perform(v,2);
          check(velAt(p,gap,Rim)==90 && velAt(p,gap+4.0,Rim)==90,"A manual step can play another drum"); }
        { Slot e; e.evolve=true; const auto raw=perform(e,2*kCycleBars); pinLane(e,0,raw);
          check(laneHits(perform(e,kCycleBars),0)==laneHits(perform(Slot{},kCycleBars),0),"An evolved pin plays the default cycle with no doubled hits"); }
        { Slot z=s; z.lanes[0].steps[kickStep].probability=0; const auto p=perform(z,2);
          check(!hitAt(p,at,Kick) && !hitAt(p,again,Kick),"Probability 0 never plays the step"); }
        { Slot f=s; f.lanes[0].steps[kickStep].probability=100; bool yes=true;
          for(int i=0;i<3;++i) yes=yes && hitAt(perform(f,2),at,Kick);
          check(yes,"Probability 100 always plays the step"); }
        { Slot f=s; f.lanes[0].steps[kickStep].repeats=2; const auto p=perform(f,2);
          check(hitsIn(p,at-0.05,at+0.3,Kick)==2 && hitsIn(p,again-0.05,again+0.3,Kick)==2,"A roll doubles the step"); }
        { Slot f=s; f.lanes[0].steps[kickStep].flam=true; const auto p=perform(f,2);
          std::vector<double> t;
          for(const auto& x:p.notes) if(!x.percussionLayer && x.voice==Kick && x.beat>=at-0.05 && x.beat<at+0.3) t.push_back(x.beat);
          std::sort(t.begin(),t.end());
          check(hitsIn(p,at-0.05,at+0.3,Kick)==2 && t.size()==2 && std::abs(t[1]-t[0])<0.15,"A flam is two strokes close together"); }
    }
    // ---------------------------------------------------------------- microtiming through the real player
    {
        Slot s;
        const auto base=perform(s,1);
        int k=-1,other=-1;
        for(const auto& n:base.notes)
            if(!n.percussionLayer && n.voice==Kick && n.beat<4)
            {
                const int st=(int) std::lround(n.beat/0.25);
                if(st>=1 && st<=10){ if(k<0) k=st; else if(st!=k && other<0) other=st; }
            }
        check(k>=0 && other>=0,"Two kick steps to compare timing against");
        const int note=viewOf(Kit()).notes[0];
        auto times=[](const std::vector<std::tuple<double,int,int>>& all,int nn,double from,double to){
            std::vector<double> t;
            for(const auto& e:all) if(std::get<1>(e)==nn && std::get<0>(e)>from && std::get<0>(e)<to) t.push_back(std::get<0>(e));
            return t;
        };
        for(int ms : {40,-40})
        {
            Slot off=s; off.lanes[0].steps[k].offsetMs=ms;
            const auto plain=audible(s,4), moved=audible(off,4);
            const double shift=ms*0.002;              // 40 ms at 120 bpm is exactly 0.08 beats
            const auto a=times(plain,note,(double) k*0.25-0.15,((double) k+1)*0.25+0.15);
            const auto b=times(moved,note,(double) k*0.25-0.15,((double) k+1)*0.25+0.15);
            bool same=a.size()==b.size() && !a.empty();
            for(size_t i=0;same && i<a.size();++i) same=std::abs(b[i]-a[i]-shift)<2e-3;
            check(same,"Microtiming moves the edited step by its exact offset");
            const auto c=times(plain,note,(double) other*0.25-0.15,((double) other+1)*0.25+0.15);
            const auto d=times(moved,note,(double) other*0.25-0.15,((double) other+1)*0.25+0.15);
            bool still=c.size()==d.size();
            for(size_t i=0;still && i<c.size();++i) still=std::abs(d[i]-c[i])<1e-6;
            check(still,"Untouched steps keep their exact timing");
        }
    }
    // ---------------------------------------------------------------- native meter, two-bar lanes
    for(int m : {3,6,12})
    {
        Slot s; s.meter=m;
        Slot h=s; h.lanes[0].steps[5].velocity=100;
        check(hitAt(perform(h,1),5.0/3.0,Kick),"A native meter lays its 12 lane steps out at thirds of the bar");
    }
    {
        Slot s;
        const auto plain=perform(s,4);
        const auto base=laneHits(plain,0);
        Slot one=s; one.lanes[0].steps[20].velocity=100;
        check(laneHits(perform(one,4),0)==base,"A one-bar lane ignores steps past 16, generated kick or not");
        const int forced=37;      // a velocity the unedited groove never plays on the kick
        check(velAt(plain,5.0,Kick)!=forced,"The forced velocity is distinct from the unedited groove");
        one.lanes[0].steps[20].velocity=forced; one.lanes[0].bars=2;
        const auto wide=perform(one,4);
        check(velAt(wide,5.0,Kick)==forced && velAt(wide,13.0,Kick)==forced,"A two-bar lane reaches step 32 in every phrase");
        Slot three; three.meter=3; three.lanes[0].bars=2; three.lanes[0].steps[17].velocity=90;
        check(hitAt(perform(three,2),17.0/3.0,Kick),"Two 3/4 bars give the lane 24 steps");
    }
    {
        Slot s; s.evolve=true;
        s.lanes[0].steps[3].repeats=4; s.lanes[0].steps[7].probability=50;
        s.lanes[1].steps[2].flam=true; s.lanes[2].steps[1].offsetMs=-40; s.lanes[3].bars=2;
        const auto a=perform(s,8), b=perform(s,8);
        check(same(a.notes,b.notes) && a.lengthBeats==b.lengthBeats,"Edited lanes render deterministically");
    }
    // ---------------------------------------------------------------- section shaping: density, energy, entry, ramp, transition
    {
        std::array<Slot,kNumSlots> bank; bank.fill(Slot{}); bank[0].layer.enabled=true;
        auto run=[&](const Song& song){ return performSong(song,bank,120); };
        auto primaryCount=[](const Performance& p){ int n=0; for(const auto& x:p.notes) if(!x.percussionLayer) ++n; return n; };
        auto avgVel=[](const Performance& p){ double s=0; int n=0; for(const auto& x:p.notes) if(!x.percussionLayer){ s+=x.vel; ++n; } return n? s/n : 0.0; };
        auto weightOf=[](const Performance& p,double from,double to){
            double w=0; for(const auto& n:p.notes) if(!n.percussionLayer && n.beat>=from-1e-6 && n.beat<to-1e-6) w+=n.vel;
            return w;
        };
        auto layerCount=[](const Performance& p,double from,double to){
            int n=0; for(const auto& x:p.notes) if(x.percussionLayer && x.beat>=from-1e-6 && x.beat<to-1e-6) ++n;
            return n;
        };
        Song hi; hi.sections={{.slot=0,.bars=4,.lead=Lead::Straight,.density=50}};
        Song lo; lo.sections={{.slot=0,.bars=4,.lead=Lead::Straight,.density=-50}};
        check(primaryCount(run(hi))>primaryCount(run(lo)),"A density shift fills and thins the groove");
        Song up; up.sections={{.slot=0,.bars=4,.lead=Lead::Straight,.energy=50}};
        Song down; down.sections={{.slot=0,.bars=4,.lead=Lead::Straight,.energy=-50}};
        check(avgVel(run(up))>avgVel(run(down)),"An energy shift lifts and drops the touch");
        Song on; on.sections={{.slot=0,.bars=4,.lead=Lead::Straight}};
        check(layerCount(run(on),0,4)>0,"An inherited entry starts the percussion with the section");
        Song late; late.sections={{.slot=0,.bars=4,.lead=Lead::Straight,.entry=2}};
        const auto entered=run(late);
        check(layerCount(entered,0,4)==0 && layerCount(entered,4,8)>0,"The percussion waits for its entry bar");
        Song never; never.sections={{.slot=0,.bars=4,.lead=Lead::Straight,.entry=0}};
        check(layerCount(run(never),0,16)==0,"Entry 0 keeps the percussion out of the section");
        Song last; last.sections={{.slot=0,.bars=4,.lead=Lead::Straight,.entry=4}};
        const auto tail=run(last);
        check(layerCount(tail,0,12)==0 && layerCount(tail,12,16)>0,"Entry on the last bar starts the percussion on that bar");
        Song fast; fast.sections={{.slot=0,.bars=2,.lead=Lead::Straight,.energy=-50},
                                  {.slot=0,.bars=6,.lead=Lead::Straight,.energy=50}};
        Song slow=fast; slow.sections[1].ramp=8;
        const auto now=run(fast), eased=run(slow);
        check(weightOf(now,8,12)>weightOf(eased,8,12) && weightOf(eased,8,12)<weightOf(eased,16,24),
              "A ramp eases from the source level to the target");
        Song plain; plain.sections={{.slot=0,.bars=4,.lead=Lead::Straight},{.slot=0,.bars=2,.lead=Lead::Straight}};
        Song fill=plain; fill.sections[0].transition=2;
        const auto a=run(plain), b=run(fill);
        std::vector<Note> headA,headB;
        for(const auto& x:a.notes) if(x.beat<14.0) headA.push_back(x);
        for(const auto& x:b.notes) if(x.beat<14.0) headB.push_back(x);
        bool fillZone=false;
        for(const auto& x:b.notes) if(x.beat>=14.0 && x.beat<16.0) fillZone=true;
        check(same(headA,headB) && fillZone,"A manual transition only reshapes the last beats");
    }
    return failures;
}
