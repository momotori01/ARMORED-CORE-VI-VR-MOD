// The host's choice DIFFICULTY SCALING, one of three (BACKLOG 62): whole lobbies of two to four, what the rows and the list say, and the
// choice kept from one run to the next.
#include "coop_lobby_mock.hpp"
#include "coop_lobby_panel.hpp"
#include "coop_scale_file.hpp"
#include <cstdio>
#include <cstdlib>
#pragma comment(lib,"gdi32.lib")
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"scale line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
using namespace ac6::coopnative;
namespace lb=ac6::lobby;
using lb::Phase;using lb::Note;using Where=lb::Link::Where;using S=lb::Scale;
std::wstring named(int32_t id){return id==1?L"南岸倉庫確保":std::wstring{};}
struct PC {
    lb::Net::Port port;lb::Room room;Desk desk;
    PC(lb::Net& n,lb::Id id,std::wstring name):port(n,id,std::move(name)),room(id,port),desk(room,port,named){port.lobby=&room;n.ports.push_back(&port);}
};
struct Party {
    lb::Net net;std::vector<std::unique_ptr<PC>> pc;
    explicit Party(unsigned n,unsigned lost=0){net.lost=lost;const wchar_t* names[]{L"ハヤブサ",L"Quiet_Lamp",L"雨あがり",L"KITE"};for(unsigned i=0;i<n;++i) pc.push_back(std::make_unique<PC>(net,10+i,names[i]));}
    ~Party(){for(auto& p:pc) p->port.lobby=nullptr;}
    PC& operator[](size_t i){return *pc[i];}
    void run(uint64_t ms){for(const auto end=net.ms+ms;net.ms<end;){net.tick(net.ms+16);for(auto& p:pc){p->room.tick(net.ms,p->port.at==Where::Garage);(void)p->desk.tick();}}}
    void gather(){
        CHECK(pc[0]->desk.press(Row::First));run(400);
        for(size_t i=1;i<pc.size();++i){CHECK(pc[i]->desk.press(Row::Second));run(100);CHECK(pc[i]->desk.press(Row::First));run(1500);}
        for(auto& p:pc) CHECK(p->desk.view().lines.size()==pc.size());
        CHECK(pc[0]->desk.mission(1));run(1500);
    }
    void allReady(){for(auto& p:pc) if(!p->room.isReady()) CHECK(p->desk.press(Row::Ready));run(1800);}
    unsigned lamps(size_t at){unsigned n=0;for(const auto& s:pc[at]->room.seats()) n+=s.ready;return n;}
};
unsigned saved=0;
void rows(const char* name,const View& v,std::optional<Row> at){
    std::ofstream out(std::string(name)+".rows.txt",std::ios::binary);
    const auto utf8=[](const std::wstring& s){std::string o(size_t(WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr)),' ');
        WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),o.data(),int(o.size()),nullptr,nullptr);return o;};
    for(const auto r:kRows) if(r!=Row::Coop) out<<(at==r?'*':' ')<<(grey(r,v)?'~':' ')<<utf8(rowText(r,v,true).caption)<<'\n';
    out<<utf8(rowText(at.value_or(Row::Coop),v,true).help)<<'\n';
}
void save(LobbyPanel& p,const char* name){const auto& a=p.pixels();std::ofstream(std::string(name)+".rgba",std::ios::binary).write(reinterpret_cast<const char*>(a.data()),std::streamsize(a.size()*4));++saved;}

void whole(unsigned n,unsigned lost){
    Party t(n,lost);const uint64_t slow=lost?2500:700;
    CHECK(act(Row::Scale,t[0].desk.view())==Act::None && t[0].desk.view().scale==S::Add && grey(Row::Scale,t[0].desk.view()));   // no lobby: nothing to choose
    CHECK(!t[0].desk.turns(Row::Scale) && !t[0].desk.side(1,Row::Scale));
    t.gather();
    for(auto& p:t.pc) CHECK(p->desk.view().scale==S::Add && act(Row::Scale,p->desk.view())==(p==t.pc[0]?Act::Scale:Act::None) && p->desk.turns(Row::Scale)==(p==t.pc[0]));
    CHECK(!t[1].desk.press(Row::Scale) && !t[1].desk.side(-1,Row::Scale) && !t[1].room.scale(S::Off));
    // Everybody is READY and the seconds run: another choice stops it, on every PC, and says why.
    t.allReady();CHECK(t[0].desk.view().phase==Phase::Count && t.lamps(0)==n);
    CHECK(t[0].desk.side(-1,Row::Scale));t.run(slow);
    for(size_t i=0;i<n;++i) CHECK(t[i].desk.view().scale==S::Off && !t.lamps(i) && t[i].desk.view().phase==Phase::Gather && t[i].room.note()==(i?Note::Scaled:Note::None));
    t.run(4000);for(auto& p:t.pc) CHECK(p->port.went.empty());
    // Out with each of the three: the same for everybody, until the end of that sortie. crew, how many the enemies are
    // made for, and whether there are more of them.
    const auto is=[&](unsigned made,bool only){for(auto& p:t.pc) if(p->room.crew()!=n || p->room.difficulty()!=made || p->room.onlyStronger()!=only) return false;return true;};
    for(const auto choice:{S::Off,S::Strengthen,S::Add}){
        if(t[0].desk.view().scale!=choice) CHECK(t[0].room.scale(choice));
        t.run(slow);t.allReady();for(size_t i=1;i<n;++i) CHECK(t[i].room.note()==Note::None);
        t.run(3500+2*slow);const unsigned made=choice==S::Off?1:n;const bool only=choice==S::Strengthen;
        CHECK(is(made,only));for(auto& p:t.pc) CHECK(!p->desk.view().canScale && p->desk.view().scale==choice);
        for(const auto other:{S::Off,S::Add,S::Strengthen}) CHECK(!t[0].room.scale(other));
        CHECK(!t[0].desk.press(Row::Scale) && !t[0].desk.side(1,Row::Scale) && !t[0].desk.side(-1,Row::Scale));t.run(1000);CHECK(is(made,only));
        // The host is back first and changes it: who is still out keeps what the sortie began with.
        t[0].port.at=Where::Garage;t.run(slow);CHECK(!t[0].room.difficulty() && !t[0].room.onlyStronger() && t[0].desk.press(Row::Scale));t.run(slow);
        for(size_t i=1;i<n;++i) CHECK(t[i].room.difficulty()==made && t[i].room.onlyStronger()==only && t[i].desk.view().scale==S((int(choice)+1)%3));
        for(size_t i=1;i<n;++i) t[i].port.at=Where::Garage;
        t.run(slow);for(auto& p:t.pc) CHECK(!p->room.difficulty() && !p->room.onlyStronger() && !p->room.crew());
    }
    // One of them leaves on the way: the others go on with the number of the crew.
    CHECK(t[0].room.scale(S::Strengthen));t.run(slow);t.allReady();t.run(3500+2*slow);CHECK(is(n,true));
    CHECK(t[n-1].desk.press(Row::Leave));t.run(slow);for(size_t i=0;i+1<n;++i) CHECK(t[i].room.difficulty()==n && t[i].room.onlyStronger());
}
void kept(){
    // The choice stays with the host's own lobby: the next one begins with it. A guest takes the host's and keeps the own.
    Party t(2);CHECK(t[1].room.scale(S::Off) && t[1].room.wantsScale()==S::Off && !t[1].desk.view().in());t.run(50);CHECK(t[1].desk.view().scale==S::Off);
    t.gather();CHECK(t[1].desk.view().scale==S::Add && t[1].room.wantsScale()==S::Off && t[0].room.wantsScale()==S::Add);
    CHECK(t[1].desk.press(Row::Leave) && t[0].desk.press(Row::Leave));t.run(300);
    CHECK(t[1].desk.press(Row::First));t.run(400);auto& d=t[1].desk;CHECK(d.view().in() && d.view().scale==S::Off && t[1].room.table_().scale==S::Off);
    // Press: round and round. Left and right: from end to end.
    for(const auto s:{S::Add,S::Strengthen,S::Off}) CHECK(d.press(Row::Scale) && d.view().scale==s);
    CHECK(!d.side(-1,Row::Scale) && d.side(1,Row::Scale) && d.view().scale==S::Add && d.side(1,Row::Scale) && d.view().scale==S::Strengthen && !d.side(1,Row::Scale) && d.side(-1,Row::Scale) && d.view().scale==S::Add);
    CHECK(!d.side(0,Row::Scale) && !d.turns(Row::First) && !d.turns(Row::Leave) && d.press(Row::First) && d.view().page==Page::Voices && d.turns(Row::First) && !d.turns(Row::Scale) && !d.side(1,Row::Scale) && d.press(Row::Leave));
    // The same choice again is no other plan; a table with an odd value is not taken.
    auto& room=t[1].room;const auto plan=room.table_().plan;CHECK(room.scale(S::Add) && room.table_().plan==plan && room.scale(S::Off) && room.table_().plan!=plan);
    auto b=room.table_().bytes();for(const auto s:{S::Off,S::Add,S::Strengthen}){b[7]=uint8_t(s);CHECK(lb::Table::read(b)->scale==s);}b[7]=3;CHECK(!lb::Table::read(b));
    const std::filesystem::path file=L"scale-test.ini";std::error_code e;std::filesystem::remove(file,e);
    {ScaleFile f(file);CHECK(f.start()==S::Add && !f.step(S::Add) && !std::filesystem::exists(file) && f.step(S::Off) && !f.step(S::Off));}
    for(const auto s:{S::Strengthen,S::Add,S::Off}){{ScaleFile f(file);CHECK(f.start()!=s && f.step(s));}ScaleFile f(file);CHECK(f.start()==s);}
    // What the box of before would have left: on is more and stronger enemies, off is off.
    std::ofstream(file)<<"; on\nscale_difficulty=1\n";{ScaleFile f(file);CHECK(f.start()==S::Add);}
    std::ofstream(file)<<"; off\nscale_difficulty=0\n";{ScaleFile f(file);CHECK(f.start()==S::Off);}
    for(const char* odd:{"rubbish\n=\n","scale_difficulty=\n","scale_difficulty=7\n"}){std::ofstream(file)<<odd;ScaleFile f(file);CHECK(f.start()==S::Add);}
    std::filesystem::remove(file,e);
    // `lead=0`, written by hand, stays when the host chooses again, and so does what else stands there.
    std::ofstream(file)<<"lead=0\nmine=3\n";CHECK(!ScaleFile::leads(file));
    {ScaleFile f(file);CHECK(f.start()==S::Add && f.step(S::Off) && f.step(S::Strengthen));}
    CHECK(!ScaleFile::leads(file));{std::ifstream in(file);const std::string all{std::istreambuf_iterator<char>(in),{}};CHECK(all.find("lead=0\n")!=all.npos && all.find("mine=3\n")!=all.npos && all.find("lead=0",all.find("lead=0")+1)==all.npos);}
    {ScaleFile f(file);CHECK(f.start()==S::Strengthen);}
    std::ofstream(file)<<"lead=1\n";CHECK(ScaleFile::leads(file) && ScaleFile::leads(L"no-such-folder/x.ini"));std::filesystem::remove(file,e);
    ScaleFile nowhere(L"no-such-folder/x.ini");CHECK(nowhere.start()==S::Add && !nowhere.step(S::Off) && !nowhere.step(S::Off));
}
void texts(){
    // One sentence for each, the same for everybody: no numbers, also not in what the game shows of it.
    CHECK(scaleText(S::Add,true)==L"人数に応じて、敵の追加、強化が入ります。" && scaleText(S::Strengthen,true)==L"人数に応じて、全ての敵が強化されます。" && scaleText(S::Off,true)==L"敵の数と強さは変わりません。");
    CHECK(scaleText(S::Off,false)==L"The number and strength of enemies do not change.");
    Party t(3);t.gather();
    for(int i=0;i<3;++i){
        const auto s=t[0].desk.view().scale;
        for(auto& p:t.pc) for(const bool ja:{true,false}){
            const auto text=rowText(Row::Scale,p->desk.view(),ja);
            CHECK(p->desk.view().scale==s && text.caption==L"DIFFICULTY SCALING" && text.help==scaleText(s,ja) && text.help.find_first_of(L"0123456789")==std::wstring::npos);
        }
        CHECK(t[0].desk.press(Row::Scale));t.run(700);
    }
}
// What the chosen mission is in everybody's own save: told to all, and what it says in the rows.
void stands(){
    using lb::Stand;
    Party t(3,10);t.gather();t.run(1500);
    const auto is=[&](size_t at,std::initializer_list<Stand> want){size_t i=0;for(const auto s:want) if(t[at].desk.view().lines[i++].stand!=s) return false;return true;};
    for(size_t i=0;i<3;++i) CHECK(is(i,{Stand::Next,Stand::Next,Stand::Next}) && rowText(Row::Mission,t[i].desk.view(),true).help==L"選択中：南岸倉庫確保　全員の次のミッションです");
    CHECK(rowText(Row::Ready,t[1].desk.view(),true).help==L"READY を押すと準備完了になります");
    t[1].port.stand_=Stand::Done;t.run(1500);
    for(size_t i=0;i<3;++i) CHECK(is(i,{Stand::Next,Stand::Done,Stand::Next}));
    CHECK(rowText(Row::Mission,t[0].desk.view(),true).help==L"選択中：南岸倉庫確保" && rowText(Row::Mission,t[1].desk.view(),true).help==L"選択中：南岸倉庫確保　（ホストが選びます）");
    t[2].port.stand_=Stand::Locked;t.run(1500);
    for(size_t i=0;i<3;++i) CHECK(is(i,{Stand::Next,Stand::Done,Stand::Locked}) && t[i].desk.view().early()==(i==2) && rowText(Row::Mission,t[i].desk.view(),true).help==L"選択中：南岸倉庫確保　1 人は進行が記録されません");
    CHECK(rowText(Row::Ready,t[2].desk.view(),true).help==L"南岸倉庫確保　自分のセーブでは未解放。参加できますが、進行は記録されません" && t[2].desk.press(Row::Ready));t.run(500);
    CHECK(t[2].desk.view().ready && t.lamps(0)==1);
    auto w=lb::Word{5,6,7,lb::Place::Garage,Stand::Done}.bytes();CHECK(lb::Word::read(w)->stand==Stand::Done);w[2]=4;CHECK(!lb::Word::read(w));
}
// The pictures for the user: each of the three, at the host's and at a guest's.
void pictures(){
    Party t(3);t.gather();CHECK(t[1].desk.press(Row::Ready));t.run(500);
    ac6::LobbyEar ear;ear.mic=ac6::LobbyEar::Mic::Open;LobbyPanel host,guest;
    const auto look=[&](size_t i,std::optional<Row> at,bool ja=true){return Look{t[i].desk.view(),at,ear,ja};};
    const auto at=[](const LobbyPanel& p,int x,int y){return p.pixels()[size_t(y)*LobbyPanel::kWidth+size_t(x+LobbyPanel::kSide)];};
    const LobbyPanel::Rgba lit{126,222,206,255};const int row=LobbyPanel::rowMid(5),bottom=LobbyPanel::kHeight-1;
    // Just inside the left edge of each of the three, below its text: which one is lit.
    const auto which=[&](const LobbyPanel& p,bool ja=true){int on=-1,n=0;for(int i=0;i<3;++i) if(at(p,LobbyPanel::scaleAt(S(i),ja).first+2,row+11)==lit){on=i;++n;}return n==1?on:-1;};
    const std::pair<S,const char*> all[]{{S::Off,"off"},{S::Add,"add"},{S::Strengthen,"strengthen"}};
    for(const auto& [s,name]:all){
        CHECK(t[0].room.scale(s));t.run(500);
        const auto h="scale-host-"+std::string(name),g="scale-guest-"+std::string(name);
        CHECK(host.render(look(0,Row::Scale)) && which(host)==int(s));save(host,h.c_str());rows(h.c_str(),t[0].desk.view(),Row::Scale);
        CHECK(guest.render(look(1,Row::Scale)) && which(guest)==-1);save(guest,g.c_str());rows(g.c_str(),t[1].desk.view(),Row::Scale);
        // The guest's is lit too, only quieter: brighter than the two that do not hold.
        const auto glow=[&](S x){return at(guest,LobbyPanel::scaleAt(x,true).first+2,row+11).g;};
        for(const auto& [o,other]:all){(void)other;CHECK(o==s || glow(s)>glow(o)+20);}
        CHECK(host.render(look(0,std::nullopt,false)) && which(host,false)==int(s) && at(host,0,bottom).a>0);if(s==S::Add) save(host,"scale-english");
    }
    // Not on the other pages, which end where they did.
    CHECK(t[0].desk.press(Row::First) && host.render(look(0,Row::First)) && which(host)==-1 && at(host,0,bottom).a==0 && at(host,0,LobbyPanel::kShort-1).a>0);
}
// A guest who comes home without the host (coop_home.hpp) is out of the lobby, and says why. The others stay in it. One
// who comes home after the end is in it, whatever the last sortie was.
void parts(){
    Party t(3,10);t.gather();
    for(const bool part:{true,false}){
        t.allReady();t.run(6000);for(auto& p:t.pc) CHECK(p->room.crew()==3 && p->port.at!=Where::Garage);
        CHECK(!t[0].room.hostQuiet() && t[1].room.hostQuiet()<1500);
        // The host is home first: its list says so to those who are still out.
        for(auto& p:t.pc) CHECK(p->room.hostOut());
        t[0].port.at=Where::Garage;t.run(1500);CHECK(t[0].room.hostOut() && !t[1].room.hostOut() && !t[2].room.hostOut() && t[1].room.crew()==3);
        if(part) t[2].room.part();
        for(auto& p:t.pc) p->port.at=Where::Garage;
        t.run(2500);
        CHECK(t[0].room.in() && t[1].room.in() && t[2].room.in()==!part && t[0].desk.view().lines.size()==(part?2u:3u));
        if(!part) break;
        CHECK(t[2].room.is()==lb::Role::None && t[2].room.note()==Note::HostLost);
        CHECK(t[2].desk.press(Row::Second));t.run(100);CHECK(t[2].desk.press(Row::First));t.run(1500);CHECK(t[2].room.in());
    }
}
}
int main(){
    parts();
    texts();kept();
    for(unsigned n=2;n<=4;++n){whole(n,0);whole(n,20);}
    stands();
    pictures();
    std::printf("scale: 2 to 4 pilots, kept, %u pictures ok\n",saved);
    return 0;
}
