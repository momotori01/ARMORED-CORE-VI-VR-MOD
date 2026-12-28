// The voice of a squad from the garage to the mission and home again, the way it was played on 2026-12-24: one radio all the
// time (voice_lobby.hpp). Two to four PCs in real time (voice_party.hpp): how long a voice is gone on each part of the way,
// hits, a shutdown, COM and MUTE.
#include "voice_party.hpp"

namespace {
// What a pilot hears who is shot down: broken, then static, then nothing for four seconds, then by itself the friends
// under a faint noise.
void fall(unsigned who,Clock::time_point from,unsigned friendly,double plain){
    const auto rough=between(who,from,.4,1.8),hiss=between(who,from,2.3,3.8),none=between(who,from,4.2,7.8),faint=between(who,from,8.4,10.);
    std::printf("shot down, %c hears: rough %.3f and %.3f, static %.3f and %.3f, cut %.4f, faint %.3f and %.4f of %.3f\n",'A'+who,middle(rough,friendly).tone,noise(rough),
                middle(hiss,friendly).tone,noise(hiss),double(most(none)),middle(faint,friendly).tone,noise(faint),plain);
    // Enough of it to judge, and no stop in the sound: a block left out here and there is not one.
    const auto l=late(who,from,0,10.);
    std::printf("  its headphones: %.0f ms without a block at the most, the sound is %.0f ms shorter than the 10 s\n",l.longest*1000,l.shorter*1000);
    CHECK(l.longest<.15 && std::min({rough.size()/67200.,hiss.size()/72000.,none.size()/172800.,faint.size()/76800.})>.67);
    CHECK(middle(rough,friendly).tone<plain*.8 && noise(rough)>plain*.08);
    CHECK(middle(hiss,friendly).tone<plain*.12 && noise(hiss)>plain*.08);
    CHECK(most(none)==0);
    CHECK(middle(faint,friendly).tone>plain*.8 && noise(faint)>plain*.05 && noise(faint)<plain*.3);
}
// One evening. A and B fly, C stays in the garage. COM is on from the garage on, and nobody touches a switch.
void evening(){
    Party p(3);auto& a=p[0];auto& b=p[1];auto& c=p[2];
    p.run(2.4);for(unsigned i=0;i<3;++i) for(unsigned k=0;k<3;++k) CHECK(hears(i,k)==(k!=i));
    unsigned count[3];for(unsigned i=0;i<3;++i) count[i]=opened(i);
    double whole=0;
    const auto leg=[&](const char* name,auto go){
        size_t at[3];for(unsigned i=0;i<3;++i) at[i]=blocks(i);
        const auto t=Clock::now();go();
        Hole worst;for(unsigned i=0;i<3;++i) for(unsigned k=0;k<3;++k) if(i!=k){
            const auto h=hole(i,k,at[i]);if(h.longest>worst.longest) worst=h;
        }
        size_t waits=0;{std::lock_guard l(guard);for(const auto& x:box) waits=std::max(waits,x.size());}
        std::printf("  %-34s %5.1f s: longest without a voice %3.0f ms, waiting packets %zu\n",name,std::chrono::duration<double>(Clock::now()-t).count(),worst.longest*1000,waits);
        whole=std::max(whole,worst.longest);
        CHECK(worst.longest<.15 && waits<40);
        for(unsigned i=0;i<3;++i) CHECK(micOpen(i) && opened(i)==count[i] && p[i].panel.enabled && p[i].lamp.mic==Mic::Open && p[i].lamp.listens && channel[i]==1);
    };
    const auto place=[&](Pc& x,Place at,int mission){x.go(at,mission);};
    leg("garage",[&]{p.run(3.);});
    leg("the sortie is decided",[&]{for(auto* x:{&a,&b}){place(*x,Place::Mission,135);x->eyes=false;}p.run(1.);});
    leg("load, the picture of A stands 1.7 s",[&]{p.run(1.7,0);p.run(.5);});
    leg("load, for 8 s",[&]{p.run(8.,0);p.run(.5);});
    leg("cold cabin, the switches",[&]{for(auto* x:{&a,&b}){x->sortie();x->eyes=true;}p.run(.1);CHECK(a.panel.enabled && a.panel.lampSignal()==1);p.run(3.);});
    leg("mission",[&]{p.run(3.);});
    leg("a film without a pair of eyes",[&]{a.eyes=b.eyes=false;p.run(14.);});
    leg("mission",[&]{a.eyes=b.eyes=true;p.run(2.);});
    leg("the headset is off",[&]{a.eyes=false;p.run(4.);a.eyes=true;p.run(1.);});
    std::printf("garage to mission: no voice was gone for longer than %.0f ms\n",whole*1000);

    // A is shot down with COM on. B and C hear each other without a break. A comes through broken, is gone, and comes back
    // by itself under a noise. COM, its row in the list and the microphone stay as they are.
    const double plain=loud(1,2);
    size_t at[3];for(unsigned i=0;i<3;++i) at[i]=blocks(i);
    const auto stop=Clock::now();a.down=true;a.shutdown=1;a.ap=1;p.run(6.);
    CHECK(a.fall()==VoiceFall::Cut && a.panel.enabled && a.panel.lampSignal()==1 && !a.list.sendMuted && micOpen(0));p.run(4.4);
    fall(0,stop,1,plain);
    CHECK(a.fall()==VoiceFall::Faint && a.panel.enabled && !a.list.sendMuted && micOpen(0) && a.lamp.listens && opened(0)==count[0]);
    {const auto rough=between(1,stop,.5,1.9),hiss=between(1,stop,2.4,3.8),after=between(1,stop,4.4,7.7),back=between(1,stop,8.5,10.2);
     std::printf("A is down, B hears of A: rough %.3f and %.3f, static %.3f, cut %.4f, back %.3f and %.4f of %.3f\n",middle(rough,0).tone,noise(rough),middle(hiss,0).tone,middle(after,0).tone,middle(back,0).tone,noise(back),plain);
     // The noise of VoiceTx::sent on this voice is .047 of it after the line (16000 samples a second take the top of it), a clean voice has .002. Up
     // to 42w it was .075, a part of it without a word.
     CHECK(middle(back,0).tone>plain*.8 && noise(back)>plain*.035 && noise(back)<plain*.065 && about(middle(back,2).tone,plain));
     CHECK(middle(rough,0).tone<plain*.8 && noise(rough)>plain*.08 && middle(hiss,0).tone<plain*.12 && noise(hiss)>plain*.08);
     CHECK(middle(after,0).tone<1e-3 && noise(after)<plain*.1 && about(middle(after,2).tone,plain) && about(middle(rough,2).tone,plain));}
    {const auto h=hole(1,2,at[1]),g=hole(2,1,at[2]);std::printf("A is down: B and C are without each other for %.0f and %.0f ms at the most\n",h.longest*1000,g.longest*1000);
     CHECK(h.longest<.15 && g.longest<.15);}
    // Home. The voice of A is whole at once, and the microphone has been the same one all the time. The load has no picture
    // of A for 1.5 s.
    for(unsigned i=0;i<3;++i) at[i]=blocks(i);
    for(auto* x:{&a,&b}){place(*x,Place::Garage,0);x->eyes=false;}
    p.run(.8);CHECK(a.panel.enabled && a.lamp.mic==Mic::Open && a.fall()==VoiceFall::None && opened(0)==count[0] && hears(1,0) && hears(0,1));CHECK(clean(0,plain,.5));CHECK(clean(1,plain,.5));
    a.down=false;p.run(1.);p.run(1.5,0);p.run(.6);
    for(unsigned i=0;i<3;++i) for(unsigned k=0;k<3;++k) CHECK(hears(i,k)==(k!=i));
    for(const auto& [i,k]:{std::pair{1u,2u},std::pair{2u,1u},std::pair{0u,1u},std::pair{0u,2u}}) CHECK(hole(i,k,at[i]).longest<.2);
    CHECK(clean(1,plain));CHECK(about(loud(1,0),plain) && opened(1)==count[1] && opened(2)==count[2] && !twoOwners);
    // Out again after another shutdown, without a garage in between (a retry), while the voices are cut off: over at once.
    for(auto* x:{&a,&b}){place(*x,Place::Mission,135);x->sortie();x->eyes=true;}p.run(1.);a.down=true;a.shutdown=2;p.run(4.8);
    CHECK(a.panel.enabled && a.fall()==VoiceFall::Cut && !hears(1,0) && !hears(0,1) && hears(2,1));
    a.sortie();p.run(.9);CHECK(a.panel.enabled && a.fall()==VoiceFall::None && hears(1,0) && hears(0,1));p.run(.6);CHECK(clean(1,plain));CHECK(clean(0,plain));
    // The restart of the AC in the cut, the page of the mission's end with the AC still down, and a retry in the middle of the breakup.
    a.down=true;a.shutdown=3;p.run(5.);CHECK(!hears(1,0));a.down=false;p.run(.9);CHECK(hears(1,0) && hears(0,1));
    a.down=true;a.shutdown=4;p.run(5.);CHECK(!hears(1,0));a.ended=true;p.run(1.6);CHECK(a.down && a.fall()==VoiceFall::None && hears(1,0) && hears(0,1));CHECK(clean(1,plain));CHECK(clean(0,plain));
    // The headset is off when the AC is shot down: both voices go and come back as with it on. Put on again in between, the
    // cabin begins to show the shutdown then, and the voices do not begin anew.
    a.sortie();p.run(.6);
    for(const bool back:{false,true}){
        for(unsigned i=0;i<3;++i) at[i]=blocks(i);
        a.eyes=false;p.run(.5);a.down=true;a.shutdown+=10;p.run(1.5);CHECK(a.fall()==VoiceFall::Breaks);p.run(3.5);
        CHECK(a.fall()==VoiceFall::Cut && a.panel.enabled && micOpen(0) && !hears(1,0) && !hears(0,1) && hears(2,1));
        a.eyes=back;p.run(4.5);CHECK(a.fall()==VoiceFall::Faint && hears(1,0) && hears(0,1));
        p.run(back?3.:.2);CHECK(a.fall()==VoiceFall::Faint && hears(1,0) && hears(0,1) && noise(last(1,.6))>plain*.035);
        // Up again, also when nobody has the headset on to see it.
        a.down=false;p.run(1.);CHECK(a.fall()==VoiceFall::None);CHECK(clean(1,plain,.5));CHECK(clean(0,plain,.5));a.eyes=true;
    }
    a.sortie();a.down=true;a.shutdown=50;p.run(1.5);a.sortie();p.run(1.2);
    CHECK(hears(1,0) && hears(0,1));CHECK(clean(1,plain));CHECK(clean(0,plain));
    p.run(3.5);CHECK(a.panel.enabled && micOpen(0) && opened(0)==count[0] && hears(1,0) && hears(0,1));
    CHECK(c.panel.enabled && c.lamp.mic==Mic::Open);
}
// Every pilot has another pair of the two: A COM, B neither, C both, D MUTE. Who hears whom is the COM of the one who
// speaks and the MUTE of the one who hears, and it is the same everywhere. Set in the garage, by the rows of the list.
constexpr bool wayCom[4]{true,false,true,false},wayMute[4]{false,false,true,true};
void ways(){
    Party p(4);
    const auto matrix=[&](const char* where){
        for(unsigned i=0;i<4;++i) for(unsigned k=0;k<4;++k) if(i!=k && hears(i,k)!=(wayCom[k] && !wayMute[i])){
            ++wrong;std::fprintf(stderr,"COM and MUTE, %s (%.2f s): %c and the voice of %c: %.3f\n",where,seconds(),'A'+i,'A'+k,loud(i,k));
        }
        for(unsigned i=0;i<4;++i) CHECK(micOpen(i)==wayCom[i] && p[i].panel.enabled==wayCom[i] && p[i].list.sendMuted==!wayCom[i] &&
                                        p[i].panel.mute==wayMute[i] && p[i].mute==wayMute[i] && p[i].lamp.listens==!wayMute[i] && channel[i]==1);
    };
    const auto all=[&](Place at,int mission){for(auto& x:p.pc) x->go(at,mission);};
    p.run(2.2);
    for(unsigned i=0;i<4;++i){p[i].list.sendMuted=!wayCom[i];p[i].mute=wayMute[i];}
    p.run(1.);matrix("garage");const double plain=loud(1,0);
    all(Place::Mission,135);for(auto& x:p.pc){x->eyes=false;x->sortie();}p.run(1.2);matrix("load");
    for(auto& x:p.pc) x->eyes=true;p.run(1.2);matrix("mission");
    {const unsigned c=sentTo[0][2],d=sentTo[0][3],b=sentTo[0][1];p.run(.5);CHECK(sentTo[0][2]==c && sentTo[0][3]==d && sentTo[0][1]>b+15);}   // nothing for who does not listen
    // B and D are shot down with COM off. The others hear each other as before, B hears it, D nothing.
    {const auto stop=Clock::now();p[1].down=p[3].down=true;p[1].shutdown=p[3].shutdown=1;
     p.run(1.5);CHECK(about(loud(0,2),plain));p.run(8.9);fall(1,stop,0,plain);
     CHECK(most(between(3,stop,0,10))==0);matrix("B and D down");p[1].down=p[3].down=false;p.run(1.);matrix("up again");CHECK(clean(1,plain,.8));}
    // A is shot down with COM on, and moves the switch off and on while the voice is cut off: it comes back when it would have.
    {p[0].down=true;p[0].shutdown=1;p.run(5.2);CHECK(p[0].panel.enabled && micOpen(0) && !p[0].panel.mute && !hears(1,0));
     p[0].hand(false);p.run(.6);CHECK(!micOpen(0) && p[0].list.sendMuted);p[0].hand(true);p.run(1.1);CHECK(micOpen(0) && !hears(1,0) && !hears(0,2) && p[0].fall()==VoiceFall::Cut);
     p.run(3.2);CHECK(hears(1,0) && noise(last(1,.8))>plain*.035 && hears(0,2));
     p[0].down=false;p.run(1.);matrix("A up again");}
    // A switch that is moved in the cabin is moved in the list, and the other way round.
    p[1].hand(true);p[2].panel.mute=false;p.run(.8);CHECK(!p[1].list.sendMuted && !p[2].mute && hears(0,1) && hears(2,0));
    p[1].list.sendMuted=true;p[2].mute=true;p.run(.6);matrix("back by the list");
    all(Place::Garage,0);p.run(1.5);matrix("home");
    all(Place::Test,7970);p.run(1.2);matrix("AC TEST");
    for(auto& x:p.pc){x->down=true;x->shutdown=2;}
    p.run(4.8);matrix("AC TEST, down");CHECK(clean(1,plain,.8));
}
// MUTE for long, with two friends who talk all the time: one in the same mission, one in the garage.
void mute(){
    Party p(3);auto& a=p[0];auto& b=p[1];auto& c=p[2];
    const auto press=[&]{a.panel.mute=!a.panel.mute;};
    const auto silent=[]{return top(0,.4)==0;};
    const auto talk=[](bool on){std::lock_guard l(guard);ear[1].talks=ear[2].talks=on;};
    p.run(2.2);for(auto* x:{&a,&b}) x->go(Place::Mission,135);
    p.row(0,1).volume=.5f;p.run(1.);
    const double fromB=loud(0,1),fromC=loud(0,2),own=loud(1,0);
    CHECK(fromB>.02 && fromC>.02 && own>.02 && hears(2,0));
    // Only the friends are gone. COM, VOL and the microphone stay, the others hear this pilot as loud as before.
    const unsigned mics=opened(0);
    press();p.run(.6);
    CHECK(silent() && a.panel.enabled && a.panel.volume==.65f && micOpen(0) && opened(0)==mics && !a.lamp.listens);
    CHECK(about(loud(1,0),own) && about(loud(2,0),own));
    // The word of it does not reach them, and they go on: for as long as it takes them to say 1400 packets, more than a
    // radio that opens may find (VoiceWorker::drainMost), nothing gathers.
    a.told=false;size_t gathered=0;const auto came=[]{std::lock_guard l(guard);return sentTo[1][0]+sentTo[2][0];};
    const auto from=came();
    for(int n=0;n<30;++n){p.run(.5);std::lock_guard l(guard);gathered=std::max(gathered,box[0].size());}
    std::printf("MUTE: %u packets came in 15 s, never more than %zu waited\n",came()-from,gathered);
    CHECK(came()-from>1024 && gathered<60 && silent() && a.panel.enabled && micOpen(0) && opened(0)==mics);
    // One of them goes and comes back: the line is made anew, the button stays.
    p.leave(0,2);p.leave(1,2);c.list.room=0;p.run(.9);CHECK(silent() && a.panel.mute && a.panel.enabled && hears(1,0));
    p.join(0,2);p.join(1,2);c.list.room=kLobby;p.run(2.4);CHECK(silent() && a.panel.enabled && hears(2,0) && hears(1,2));
    // Let go a moment after they have stopped: nothing of it comes late. Then both as loud as before.
    talk(false);p.run(.2);press();p.run(.6);CHECK(top(0,.6)<1e-3);
    talk(true);p.run(.7);CHECK(about(loud(0,1),fromB) && about(loud(0,2),fromC));
    // The usual way, where they stop sending: heard again at once.
    a.told=true;press();p.run(1.);{const auto n=came();p.run(.4);CHECK(came()==n && silent());}
    press();p.run(.65);CHECK(a.lamp.listens && about(loud(0,1),fromB) && about(loud(0,2),fromC));
    // On, and home: it stays on, the list says so, and is let go there. The two tones of the own microphone are heard with it.
    press();p.run(.3);a.go(Place::Garage);p.run(1.);CHECK(silent() && a.mute && a.lamp.mic==Mic::Open && hears(1,0) && hears(2,0));
    a.list.sendMuted=true;p.run(.35);CHECK(top(0,.35)>.05);a.list.sendMuted=false;p.run(.5);
    a.mute=false;p.run(.7);CHECK(!a.panel.mute && hears(0,1) && hears(0,2));
}
// Hits, somebody who comes and goes, the last friend.
void air(){
    Party p(3);auto& a=p[0];auto& b=p[1];auto& c=p[2];
    p.run(2.2);for(auto* x:{&a,&b,&c}) x->go(Place::Mission,7970);p.run(1.2);
    const auto clear=middle(last(0,.4),1);const double voice=clear.tone;CHECK(voice>.02);CHECK(clean(0,voice,.8,.15));
    // The own VOL is the own ear only. At 0 nothing goes to the headphones, and the microphone stays.
    a.panel.volume=.65f/4;p.run(.8);CHECK(about(loud(0,1),voice/4,.25));a.panel.volume=0;p.run(.6);
    {const auto n=blocks(0);p.run(.3);CHECK(blocks(0)==n && hears(1,0) && micOpen(0));}a.panel.volume=.65f;p.run(.6);
    // A heavy hit: 20 % of the AP. Noise and gaps on the voice that is sent for three seconds, not on the one heard there.
    b.ap=8000;p.run(1.2);
    CHECK(noise(last(0,1.))>voice*.05 && hears(1,0));CHECK(clean(1,voice,.8,.2));
    p.run(2.9);CHECK(about(loud(0,1),voice));CHECK(clean(0,voice,.8,.2));
    // The way between two of them is gone for a moment: the voice is back by itself.
    {const unsigned was[2]{opened(0),opened(1)};
     {std::lock_guard l(guard);broken[0][1]=broken[1][0]=true;}
     p.run(1.5);CHECK(!hears(1,0) && hears(2,0) && a.panel.enabled && b.panel.enabled);
     {std::lock_guard l(guard);broken[0][1]=broken[1][0]=false;}
     p.run(.8);CHECK(hears(1,0) && hears(0,1) && opened(0)==was[0] && opened(1)==was[1]);}
    // C leaves the lobby, and comes back. A and B keep talking.
    {const auto at=blocks(0);p.leave(0,2);p.leave(1,2);c.list.room=0;const unsigned to=sentTo[0][2];p.run(1.5);
     CHECK(!micOpen(2) && c.lamp.mic==Mic::Closed && sentTo[0][2]<=to+8 && hears(0,1) && hears(1,0) && hole(0,1,at).longest<.35);
     p.join(0,2);p.join(1,2);c.list.room=kLobby;p.run(2.4);for(unsigned i=0;i<3;++i) for(unsigned k=0;k<3;++k) CHECK(hears(i,k)==(k!=i));}
    // The last friends leave one who is down: no radio, no tries. Somebody is there again: heard, and COM as it is.
    a.down=true;a.shutdown=1;p.run(.5);p.leave(0,1);p.leave(0,2);b.list.room=c.list.room=0;p.run(.4);
    {unsigned n;{std::lock_guard l(guard);n=ear[0].starts;}p.run(1.5);std::lock_guard l(guard);CHECK(!channel[0] && !ear[0].mic && ear[0].starts==n);}
    a.down=false;p.join(0,1);b.list.room=kLobby;p.run(2.6);CHECK(hears(0,1) && hears(1,0));
}
// The game keeps every processor busy, as in a load, and shows no picture.
void busy(){
    Party p(2);p.run(2.4);const auto at=blocks(0),to=blocks(1);
    std::atomic<bool> done{};std::vector<std::thread> all;std::atomic<unsigned> sum{};
    for(unsigned i=0;i<std::max(2u,std::thread::hardware_concurrency());++i) all.emplace_back([&]{unsigned n=1;while(!done) n=n*1664525u+1013904223u;sum+=n;});
    for(auto& x:p.pc) x->go(Place::Mission,135);p.run(3.,0);
    done=true;for(auto& t:all) t.join();
    const auto in=hole(0,1,at),out=hole(1,0,to);
    std::printf("every processor is busy: longest without a voice %.0f and %.0f ms, %u and %u of %u blocks\n",in.longest*1000,out.longest*1000,in.without,out.without,in.all);
    CHECK(in.longest<.3 && out.longest<.3);
}
}  // namespace

int main(int argc,char** argv){
    std::setvbuf(stdout,nullptr,_IONBF,0);
    const std::string_view only=argc>1?argv[1]:"";
    Watch watch;
    const auto play=[&](const char* name,auto what){if(only.empty() || only==name) scene(watch,name,[&]{what();return 0;});};
    play("evening",evening);
    play("ways",ways);
    play("mute",mute);
    play("air",air);
    play("busy",busy);
    CHECK(!twoOwners);
    if(wrong){std::fprintf(stderr,"voice of a squad: %u checks failed\n",wrong);return 1;}
    std::printf("voice of a squad: garage to mission and home, films, loads, a shutdown, COM and MUTE, hits, coming and going ok (%.0f s)\n",seconds());
}
