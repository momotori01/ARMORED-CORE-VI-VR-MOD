// The list beside the rows, from lobbies that really ran (coop_lobby_mock.hpp). Every picture is written as raw RGBA
// for build/tmp/ws-coop/tools/lay.py, which lays it over a picture of the garage.
#include "coop_lobby_mock.hpp"
#include "coop_lobby_panel.hpp"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#pragma comment(lib,"gdi32.lib")
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"lobby panel line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
using namespace ac6::coopnative;
namespace lb=ac6::lobby;
using Port=lb::Net::Port;
const std::wstring kFirst=L"南岸倉庫確保",kSecond=L"輸送列車の護衛";
std::wstring named(int32_t id){return id==1?kFirst:id==2?kSecond:std::wstring{};}
struct PC {
    Port port;lb::Room room;Desk desk;bool menu=true;
    PC(lb::Net& n,lb::Id id,std::wstring name):port(n,id,std::move(name)),room(id,port),desk(room,port,named){port.lobby=&room;n.ports.push_back(&port);}
};
struct Party {
    lb::Net net;std::vector<std::unique_ptr<PC>> pc;
    explicit Party(std::initializer_list<const wchar_t*> names){lb::Id id=10;for(const auto* n:names) pc.push_back(std::make_unique<PC>(net,id++,n));}
    ~Party(){for(auto& p:pc) p->port.lobby=nullptr;}
    PC& operator[](size_t i){return *pc[i];}
    void run(uint64_t ms){for(const auto end=net.ms+ms;net.ms<end;){net.tick(net.ms+16);for(auto& p:pc){p->room.tick(net.ms,p->menu);(void)p->desk.tick();}}}
};
unsigned saved=0;
// What the rows of the game's own list say at that moment, for a picture made without the game (tools/lay.py): the
// row with the bar, grey or not, caption; the last line is the help line.
void rows(const char* name,const View& v,std::optional<Row> at){
    std::ofstream out(std::string(name)+".rows.txt",std::ios::binary);
    const auto utf8=[](const std::wstring& s){std::string o(size_t(WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr)),' ');
        WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),o.data(),int(o.size()),nullptr,nullptr);return o;};
    for(const auto r:{Row::First,Row::Second,Row::Mission,Row::Replay,Row::Ready,Row::Scale,Row::Leave}) out<<(at==r?'*':' ')<<(grey(r,v)?'~':' ')<<utf8(rowText(r,v,true).caption)<<'\n';
    out<<utf8(rowText(at.value_or(Row::Coop),v,true).help)<<'\n';
}
size_t save(LobbyPanel& p,const char* name){
    const auto& a=p.pixels();CHECK(a.size()==size_t(LobbyPanel::kWidth)*LobbyPanel::kHeight);
    std::ofstream(std::string(name)+".rgba",std::ios::binary).write(reinterpret_cast<const char*>(a.data()),std::streamsize(a.size()*4));++saved;
    size_t lit=0;for(const auto& c:a) lit+=c.r==126 && c.g==222 && c.b==206;return lit;
}
// AC6VR_COOP_MOCK=1: the pretended friends stay out as long as the own game does, are home 4 s after it, and the same lobby goes out again.
void mockHome(){
    using Where=lb::Link::Where;
    Where at=Where::Garage;int out=0;uint64_t ms=5000;
    MockLobby m(named,[]{lb::Gear g;g.print=1;g.ids.fill(1);return std::optional(g);},
                [&](int32_t id){if(id!=1 || at!=Where::Garage) return false;at=Where::Away;++out;return true;},[&]{return at;});
    const auto run=[&](uint64_t t){for(const auto end=ms+t;ms<end;){ms+=16;m.tick(ms,at==Where::Garage);}};
    const auto home=[&]{const auto& l=m.desk().view().lines;return std::count_if(l.begin(),l.end(),[](const auto& x){return x.place==lb::Place::Menu || x.place==lb::Place::Garage;});};
    run(200);CHECK(m.desk().press(Row::First));run(9000);CHECK(m.desk().view().lines.size()==3 && m.desk().mission(1));
    for(int sortie=1;sortie<=2;++sortie){
        run(5000);CHECK(m.desk().view().lines.size()==3 && home()==3 && m.desk().press(Row::Ready));
        run(9000);CHECK(out==sortie && at==Where::Away);
        run(20000);CHECK(home()==0);
        at=Where::Garage;run(3000);CHECK(home()==1);
        run(3000);CHECK(home()==3);
    }
}
}
// AC6VR_COOP_MOCK=1 as a guest, with a clock like the game's: the two lobbies of friends are in the list, the one with
// another version cannot be entered, the other has room for this pilot, and all go out together.
void mockGuest(){
    using Where=lb::Link::Where;
    Where at=Where::Garage;int out=0;uint64_t ms=135298015;
    MockLobby m(named,[]{lb::Gear g;g.print=1;g.ids.fill(1);return std::optional(g);},
                [&](int32_t){if(at!=Where::Garage) return false;at=Where::Away;++out;return true;},[&]{return at;});
    const auto run=[&](uint64_t t){for(const auto end=ms+t;ms<end;){ms+=16;m.tick(ms,at==Where::Garage);}};
    run(6000);CHECK(m.desk().press(Row::Second));run(400);
    const auto& v=m.desk().view();CHECK(v.page==Page::Join && v.choices.size()==2);
    size_t ours=9;for(size_t i=0;i<2;++i) if(v.choices[i].mark==lb::Mark::Ours) ours=i;
    CHECK(ours<2 && v.choices[1-ours].mark==lb::Mark::Other && v.choices[ours].pilots==2);
    CHECK(m.desk().press(ours?Row::Second:Row::First));run(1500);
    CHECK(m.desk().lobby().is()==lb::Role::Guest && m.desk().view().lines.size()==3 && m.desk().press(Row::Ready));
    run(9000);CHECK(out==1 && at==Where::Away);
}
int main(){
    // The names are made up.
    Party t({L"ハヤブサ",L"Quiet_Lamp",L"雨の日の配達員・長い名前の例です",L"KITE"});
    LobbyPanel host,guest;ac6::LobbyEar ear;ear.mic=ac6::LobbyEar::Mic::Open;
    const auto look=[&](size_t i,std::optional<Row> at=std::nullopt){return Look{t[i].desk.view(),at,ear,true};};
    CHECK(!LobbyPanel::shown(t[0].desk.view()));
    CHECK(rowText(Row::First,t[0].desk.view(),true).caption==L"HOST LOBBY" && rowText(Row::Second,t[0].desk.view(),true).caption==L"JOIN LOBBY");
    CHECK(act(Row::First,t[0].desk.view())==Act::Open && act(Row::Ready,t[0].desk.view())==Act::None && act(Row::Leave,t[0].desk.view())==Act::None);
    CHECK(t[1].desk.press(Row::Second) && t[1].desk.view().page==Page::Join && LobbyPanel::shown(t[1].desk.view()) && t[1].desk.view().choices.empty());
    CHECK(rowText(Row::First,t[1].desk.view(),true).caption==L"NO LOBBY" && guest.render(look(1)));save(guest,"join-empty");
    CHECK(t[0].desk.press(Row::First));t.run(400);
    CHECK(LobbyPanel::shown(t[0].desk.view()) && host.render(look(0)));save(host,"host-alone");
    CHECK(rowText(Row::First,t[0].desk.view(),true).caption==L"MEMBERS 1/4" && act(Row::Mission,t[0].desk.view())==Act::Mission && act(Row::Second,t[0].desk.view())==Act::Invite);
    CHECK(t[0].desk.mission(1) && !t[0].desk.mission(77));t.run(200);
    // The row it was chosen with says what is chosen.
    const auto says=[&](size_t i,Row r){return rowText(r,t[i].desk.view(),true).help.starts_with(L"選択中："+std::wstring(kFirst));};
    CHECK(act(Row::Replay,t[0].desk.view())==Act::Mission && says(0,Row::Mission) && !says(0,Row::Replay));
    CHECK(t[0].desk.mission(1,Row::Replay) && !t[0].desk.mission(77) && says(0,Row::Replay) && !says(0,Row::Mission));t.run(200);CHECK(says(0,Row::Replay));
    CHECK(host.render(look(0,Row::Replay)));save(host,"host-replay");rows("host-replay",t[0].desk.view(),Row::Replay);
    // Alone: READY can be pressed, nothing starts, and both the row and the line below the list say why.
    const auto alone=statusText(t[0].desk.view(),true);
    CHECK(alone==L"フレンドの参加を待っています（出撃は 2 人から）" && rowText(Row::Ready,t[0].desk.view(),true).help==alone);
    CHECK(t[0].desk.press(Row::Ready));t.run(6000);
    CHECK(t[0].desk.view().ready && t[0].desk.view().phase==lb::Phase::Gather && statusText(t[0].desk.view(),true)==L"1 人では出撃できません。フレンドの参加を待っています");
    CHECK(rowText(Row::Ready,t[0].desk.view(),true).help==statusText(t[0].desk.view(),true) && statusText(t[0].desk.view(),false)==L"A sortie needs two pilots. Waiting for friends");
    CHECK(host.render(look(0,Row::Ready)));save(host,"host-alone-ready");rows("host-alone-ready",t[0].desk.view(),Row::Ready);
    CHECK(t[0].desk.press(Row::Ready));t.run(200);CHECK(!t[0].desk.view().ready && statusText(t[0].desk.view(),true)==alone);
    const auto& j=t[1].desk.view();CHECK(j.choices.size()==1 && j.choices[0].mission==kFirst && rowText(Row::First,j,true).help.find(kFirst)!=std::wstring::npos);
    CHECK(guest.render(look(1,Row::First)));save(guest,"join-one");rows("join-one",t[1].desk.view(),Row::First);
    CHECK(t[1].desk.press(Row::First));t.run(900);CHECK(t[1].desk.view().in() && t[1].desk.view().page==Page::Main);
    CHECK(rowText(Row::First,t[1].desk.view(),true).caption==L"MEMBERS 2/4" && act(Row::Mission,t[1].desk.view())==Act::None && act(Row::Second,t[1].desk.view())==Act::None);
    CHECK(act(Row::Replay,t[1].desk.view())==Act::None && grey(Row::Replay,t[1].desk.view()) && says(1,Row::Mission) && !says(1,Row::Replay)); // where it came from is not told
    CHECK(t[0].desk.mission(1) && says(0,Row::Mission) && !says(0,Row::Replay));
    CHECK(t[2].desk.press(Row::Second));t.run(100);CHECK(t[2].desk.press(Row::First));t.run(900);
    // The host invites the fourth.
    CHECK(t[0].desk.press(Row::Second) && t[0].desk.view().page==Page::Invite && t[0].desk.view().choices.size()==1 && host.render(look(0,Row::First)));save(host,"invite");
    CHECK(t[0].desk.press(Row::First));t.run(100);CHECK(t[3].desk.view().invitedBy==L"ハヤブサ" && t[3].desk.press(Row::Second));t.run(50);
    CHECK(t[3].desk.view().choices[0].invited);LobbyPanel fourth;CHECK(fourth.render(look(3,Row::First)));save(fourth,"join-invited");
    // Two READY; the sounds of one's own list.
    ear.others[0]=.5f;ear.own=.1f;
    CHECK(t[1].desk.press(Row::Ready));t.run(400);CHECK(t[1].desk.view().ready && rowText(Row::Ready,t[1].desk.view(),true).caption==L"READY OK");
    CHECK(t[0].desk.press(Row::First) && t[0].desk.view().page==Page::Voices);
    for(int i=0;i<3;++i) CHECK(t[0].desk.side(-1,Row::Second));
    CHECK(t[0].desk.press(Row::Mission) && t[0].desk.view().lines[2].sound.muted && !t[0].desk.side(1,Row::Leave));
    CHECK(rowText(Row::First,t[0].desk.view(),true).caption==L"YOU" && rowText(Row::Second,t[0].desk.view(),true).caption==L"QUIET LAMP" && rowText(Row::Mission,t[0].desk.view(),true).caption==L"PILOT 3");
    CHECK(act(Row::Ready,t[0].desk.view())==Act::None && act(Row::Leave,t[0].desk.view())==Act::Back);
    // The own line: the microphone, and a bar only under the cursor, which says what it is.
    const auto at=[](const LobbyPanel& p,int x,int y){return p.pixels()[size_t(y)*LobbyPanel::kWidth+size_t(x+LobbyPanel::kSide)];};
    const LobbyPanel::Rgba lit{126,222,206,255};const int own=LobbyPanel::rowMid(0),row=LobbyPanel::rowMid(4);   // READY is the fifth row
    CHECK(host.render(look(0,Row::First)));save(host,"voices-own");rows("voices-own",t[0].desk.view(),Row::First);const auto bar=at(host,370,own);
    CHECK(host.render(look(0,Row::Second)));CHECK(at(host,370,own)!=bar && at(host,370,LobbyPanel::rowMid(1)).a==255);
    CHECK(host.render(look(0,Row::Second)));const auto one=save(host,"voices");rows("voices",t[0].desk.view(),Row::Second);
    const auto times=host.drawn();CHECK(host.render(look(0,Row::Second)) && host.drawn()==times);
    // MUTE ALL (90). Without the state of the cockpit the sixth row is free, as before; with it both ways lead to the same one.
    CHECK(act(Row::Scale,t[0].desk.view())==Act::None && rowText(Row::Scale,t[0].desk.view(),true).caption==L"-" && !LobbyPanel::tall(t[0].desk.view()));
    std::atomic<bool> mute{false};t[0].desk.mutes(mute);t.run(20);
    const LobbyPanel::Rgba red{240,128,84,255};const int fifth=LobbyPanel::rowMid(5),tag=26;
    const auto reds=[&](int y){int n=0;for(int x=0;x<LobbyPanel::kList;++x) n+=at(host,x,y)==red;return n;};
    CHECK(act(Row::Scale,t[0].desk.view())==Act::Hush && !grey(Row::Scale,t[0].desk.view()) && rowText(Row::Scale,t[0].desk.view(),true).caption==L"MUTE ALL");
    CHECK(rowText(Row::Scale,t[0].desk.view(),true).help==L"味方全員の声：聞こえる　　決定：ミュート" && !t[0].desk.turns(Row::Scale) && !t[0].desk.side(1,Row::Scale) && !mute);
    CHECK(host.render(look(0,Row::Scale)) && reds(fifth-11)==0 && reds(tag-11)==0);save(host,"mute-all-off");rows("mute-all-off",t[0].desk.view(),Row::Scale);
    const auto volumes=t[0].desk.view().lines;
    CHECK(t[0].desk.press(Row::Scale) && mute && t[0].desk.view().hushed==true && rowText(Row::Scale,t[0].desk.view(),true).help.find(L"決定：解除")!=std::wstring::npos);
    CHECK(host.render(look(0,Row::Scale)) && reds(fifth-11)==124 && reds(tag-11)==124);save(host,"mute-all-on");rows("mute-all-on",t[0].desk.view(),Row::Scale);
    // Nobody's own volume or mute has moved, and the friends know nothing of it.
    CHECK(t[0].desk.view().lines==volumes && t[0].desk.side(-1,Row::Second) && t[0].desk.side(1,Row::Second) && t[0].desk.view().lines==volumes && mute);
    CHECK(!t[1].desk.view().hushed && !t[0].room.voice().sendMuted && t[0].room.voice().others[0].muted==volumes[1].sound.muted);
    CHECK(t[0].desk.press(Row::Leave) && t[0].desk.view().page==Page::Main && rowText(Row::First,t[0].desk.view(),true).help.find(L"MUTE ALL")!=std::wstring::npos);
    CHECK(rowText(Row::Scale,t[0].desk.view(),true).caption==L"DIFFICULTY SCALING" && act(Row::Scale,t[0].desk.view())==Act::Scale);
    CHECK(host.render(look(0,Row::First)) && reds(tag-11)==124);save(host,"mute-all-main");rows("mute-all-main",t[0].desk.view(),Row::First);
    {auto en=look(0,Row::First);en.japanese=false;CHECK(host.render(en) && reds(tag-11)==124);save(host,"mute-all-english");}
    // The button in the cockpit puts it off: the page follows by itself.
    mute=false;t.run(20);CHECK(t[0].desk.view().hushed==false && host.render(look(0)) && reds(tag-11)==0 && rowText(Row::First,t[0].desk.view(),true).help.find(L"MUTE ALL")==std::wstring::npos);
    CHECK(t[0].desk.press(Row::First));mute=true;t.run(20);CHECK(t[0].desk.press(Row::Scale) && !mute && t[0].desk.view().hushed==false);
    CHECK(t[0].desk.press(Row::Leave) && t[0].desk.view().page==Page::Main);
    // READY at the row itself: a frame before it is pressed, lit after, and only while the COOP list is open.
    CHECK(host.render(look(0)) && at(host,-33,row).a==0 && at(host,-45,row).a==0);
    CHECK(host.render(look(0,Row::Ready)) && at(host,-33,row).a==0 && at(host,-45,row).a>0);
    CHECK(guest.render(look(1,Row::First)) && at(guest,-33,row)==lit && at(guest,-20,row).a==0 && at(guest,-60,row).a==0 && at(guest,-33,LobbyPanel::rowMid(1)).a==0);
    CHECK(host.render(look(0,Row::Ready)));save(host,"host");rows("host",t[0].desk.view(),Row::Ready);
    CHECK(guest.render(look(1,Row::Ready)));save(guest,"guest");rows("guest",t[1].desk.view(),Row::Ready);
    // The fourth comes, all READY.
    CHECK(t[3].desk.press(Row::First));t.run(900);CHECK(t[3].desk.view().in());
    // A PC without the table for catching up says so where READY is asked for, and only there.
    CHECK(statusText(t[2].desk.view(),true).starts_with(L"READY"));t[2].desk.behind(true);CHECK(statusText(t[2].desk.view(),true)==L"追いつき用のデータがありません。ゲームを再起動してください");
    CHECK(statusText(t[2].desk.view(),false)==L"Catch-up data is missing. Restart the game to rebuild it" && statusText(t[1].desk.view(),true).starts_with(L"READY"));t[2].desk.behind(false);
    t[2].menu=false;t.run(1000);CHECK(host.render(look(0)));save(host,"host-assembly");t[2].menu=true;t.run(300);
    for(const size_t i:{size_t{0},size_t{2},size_t{3}}) CHECK(t[i].desk.press(Row::Ready));
    t.run(700);CHECK(t[0].desk.view().phase==lb::Phase::Count && statusText(t[1].desk.view(),true).ends_with(L"3"));
    CHECK(host.render(look(0,Row::Ready)));const auto four=save(host,"all-ready");rows("all-ready",t[0].desk.view(),Row::Ready);CHECK(four>one+3*1500);
    CHECK(guest.render(look(1,Row::Ready)));save(guest,"all-ready-guest");
    const auto t0=std::chrono::steady_clock::now();const auto before=host.drawn();
    for(int i=0;i<40;++i){t.run(48);CHECK(host.render(look(0,Row::Ready)));}
    std::printf("%u pictures in %.1f ms\n",host.drawn()-before,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count());
    t.run(4000);CHECK(!t[0].port.went.empty() && t[3].room.crew()==4);
    for(auto& p:t.pc) p->port.at=lb::Link::Where::Garage;t.run(900);
    // The host leaves. English, and a pilot who cannot be heard.
    t.net.cut(10,11);t.run(6000);auto e=look(0);e.japanese=false;CHECK(host.render(e));save(host,"english");
    CHECK(t[0].desk.press(Row::Leave));t.run(500);CHECK(!LobbyPanel::shown(t[1].desk.view()) && rowText(Row::First,t[1].desk.view(),true).help==L"ホストの回線が切れたため、ロビーは解散しました");   // it had heard nothing of the host for 6 s
    CHECK(rowText(Row::First,t[2].desk.view(),true).help==L"ホストが退出したため、ロビーは解散しました" && rowText(Row::First,t[1].desk.view(),false).help==L"Lost the host's connection. The lobby was disbanded");
    mockHome();
    mockGuest();
    std::printf("lobby panel: %u pictures ok\n",saved);
}
