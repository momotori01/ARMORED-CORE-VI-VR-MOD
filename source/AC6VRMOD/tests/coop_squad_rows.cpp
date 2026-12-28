// The native COOP row of coop_squad_rows.hpp on a fake address space. The
// menu text and the tables are made up here with the structure of the game's.
#include "coop_squad_rows.hpp"
#include <cstdio>
#include <cstdlib>
#include <map>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"native row line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using namespace ac6;
namespace cn=coopnative;
std::string menu(){
    std::string s="<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
        "<MenuLauncher resource=\"X\" titleID=\"100000\" systemMenu=\"true\">\r\n\r\n"
        "\t<!-- ";
    s.append(1100,'c');
    return s+" -->\r\n"
        "\t<Group captionID=\"102002\" resource=\"Y\">\r\n\t\t<!-- a --><Cmd captionID=\"102001\" url=\"menu/a\"/>\r\n\t</Group>\r\n"
        "\t<!-- n --><Cmd captionID=\"100005\" url=\"menu/n\"/>\r\n"
        "\t<!-- e --><NullCmd/>\r\n\t<!-- s -->\r\n"
        "\t<Group  captionID=\"100004\"\r\n\t onclick=\"b\">\r\n\t\t<Cmd captionID=\"104001\"/>\r\n\t</Group>\r\n</MenuLauncher>";
}
struct Fake : mem::Memory {
    // Blocks at made-up heap addresses.
    mutable std::map<uintptr_t,std::vector<uint8_t>> blocks;
    mutable unsigned writes=0;
    bool readOnly=false;
    uint8_t* at(uintptr_t a,size_t n) const {
        auto i=blocks.upper_bound(a);
        if(i==blocks.begin()) return nullptr;
        --i;
        return a+n<=i->first+i->second.size()?i->second.data()+(a-i->first):nullptr;
    }
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        const auto* p=at(a,n);
        if(p) std::memcpy(out,p,n);
        return p!=nullptr;
    }
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {
        auto* p=readOnly?nullptr:at(a,n);
        if(p){std::memcpy(p,in,n);++writes;}
        return p!=nullptr;
    }
    uintptr_t base() const noexcept override {return 0x140000000;}
    void block(uintptr_t a,size_t n){blocks[a]=std::vector<uint8_t>(n);}
    template<class T> void poke(uintptr_t a,const T& v){auto* p=at(a,sizeof(T));CHECK(p);std::memcpy(p,&v,sizeof(T));}
    template<class T> T peek(uintptr_t a) const {T v{};auto* p=at(a,sizeof(T));CHECK(p);std::memcpy(&v,p,sizeof(T));return v;}
};
constexpr uintptr_t repo=0x7FF400010000,buckets=0x7FF400020000,first=0x7FF400030000,second=0x7FF400031000,text=0x7FF400040000,
    longName=0x7FF400050000,msg=0x7FF400060000,groups=0x7FF400061000,array=0x7FF400062000,fmgs=0x7FF400100000;
constexpr unsigned categories=230,captionCategory=200,helpCategory=202;
struct Game : Fake {
    std::string stock=menu();
    explicit Game(uint32_t language=0){
        for(const auto& s:mem::kSignatures){
            block(base()+s.rva,16);
            std::memcpy(at(base()+s.rva,s.size),s.bytes.data(),s.size);
        }
        block(base()+cn::rva::MenuRepository,8);block(base()+cn::rva::MsgRepository,8);block(base()+cn::rva::Language,8);
        poke(base()+cn::rva::Language,language);
        block(repo,0x200);block(buckets,8*7);block(first,0x90);block(second,0x90);block(text,stock.size());block(longName,64);
        block(msg,0x40);block(groups,8);block(array,8*categories);
    }
    void name(uintptr_t e,std::wstring_view n){
        poke<uint64_t>(e+cn::off::Res_NameSize,n.size());
        poke<uint64_t>(e+cn::off::Res_NameCap,n.size()<8?7:n.size());
        auto to=e+cn::off::Res_Name;
        if(n.size()>=8){poke<uint64_t>(to,longName);to=longName;}
        std::memcpy(at(to,n.size()*2),n.data(),n.size()*2);
    }
    void loadMenu(){
        poke<uint64_t>(base()+cn::rva::MenuRepository,repo);
        poke<uint32_t>(repo+cn::off::Repo_Buckets,7);poke<uint64_t>(repo+cn::off::Repo_Table,buckets);
        poke<uint64_t>(buckets+8*4,first);
        name(first,L"MainMenu_ForAcTest");poke<uint64_t>(first+cn::off::Res_Next,second);
        name(second,L"TopMenu");
        poke<uint64_t>(second+cn::off::Res_Data,text);poke<uint64_t>(second+cn::off::Res_Size,stock.size());
        std::memcpy(at(text,stock.size()),stock.data(),stock.size());
    }
    std::string now() const {return {reinterpret_cast<const char*>(at(text,stock.size())),stock.size()};}
    // One group per id range, as in the game: {100000..100005},{102001..102004},{104000..104010}
    uintptr_t table(unsigned category,uintptr_t f,const wchar_t* nest){
        static constexpr uint32_t ranges[][2]{{100000,100005},{102001,102004},{104000,104010}};
        block(f,0x400);
        poke<uint32_t>(f+cn::off::Fmg_One,1);poke<uint32_t>(f+cn::off::Fmg_Groups,3);
        poke<uint64_t>(f+cn::off::Fmg_Offsets,f+0x100);
        uint32_t index=0;
        for(unsigned g=0;g<3;++g){
            const std::array<uint32_t,4> row{index,ranges[g][0],ranges[g][1],0};
            poke(f+cn::off::Fmg_Group+16*g,row);
            index+=ranges[g][1]-ranges[g][0]+1;
        }
        poke<uint64_t>(f+0x100+5*8,0x300);
        std::memcpy(at(f+0x300,24),nest,2*(std::wcslen(nest)+1));
        poke<uint64_t>(base()+cn::rva::MsgRepository,msg);
        poke<uint64_t>(msg+cn::off::Msg_Groups,groups);poke<uint32_t>(msg+cn::off::Msg_Categories,categories);
        poke<uint64_t>(groups,array);poke<uint64_t>(array+8*category,f);
        return f;
    }
    void loadTexts(uintptr_t at=fmgs){table(captionCategory,at,L"NEST");table(helpCategory,at+0x1000,L"to the nest");}
    // What the game's own lookup returns: table + offset.
    std::wstring shown(uintptr_t f,uint32_t id) const {
        const unsigned i=id<102000?id-100000:id<104000?6+id-102001:10+id-104000;
        const auto o=peek<uint64_t>(f+0x100+8*i);
        if(!o) return {};
        // The game's own texts are in the fake table, ours are real constants.
        const void* own=at(f+o,2);
        return static_cast<const wchar_t*>(own?own:reinterpret_cast<const void*>(f+o));
    }
};

void xml(){
    const auto stock=menu();
    const auto changed=cn::withRow(stock);
    const auto offer=cn::withRow(stock,true);
    CHECK(offer && offer->size()==stock.size() && cn::hasRow(*offer));
    CHECK(offer->find(cn::kUpdateXml)!=std::string::npos && offer->rfind("</Group>")<offer->find(cn::kUpdateXml));
    CHECK(changed && changed->find(cn::kUpdateXml)==std::string::npos);
    CHECK(changed && changed->size()==stock.size() && cn::hasRow(*changed));
    CHECK(changed->find("NullCmd")==std::string::npos && changed->find("<!--")==std::string::npos);
    const auto nest=changed->find("captionID=\"100005\""),coop=changed->find("captionID=\"100003\""),sortie=changed->find("captionID=\"100004\"");
    CHECK(nest<coop && coop<sortie && changed->ends_with("</MenuLauncher>"));
    CHECK(changed->find("menu/storyMission")!=std::string::npos && changed->find("menu/freeMission")!=std::string::npos);
    CHECK(changed->find("menu/a")!=std::string::npos && changed->find("menu/n")!=std::string::npos);
    CHECK(!cn::withRow(*changed)); // never twice
    auto refuse=[&](std::string from,std::string to){
        auto s=stock;const auto i=s.find(from);CHECK(i!=std::string::npos);
        s.replace(i,from.size(),to);
        return !cn::withRow(s);
    };
    CHECK(refuse("<NullCmd/>",""));                     // no empty row
    CHECK(refuse("<NullCmd/>","<NullCmd/><NullCmd/>")); // not the stock layout
    CHECK(refuse("captionID=\"100004\"","captionID=\"100007\""));
    CHECK(refuse("titleID=\"100000\"","titleID=\"100001\""));
    CHECK(refuse(std::string(1100,'c'),"c"));            // no room for the row
    CHECK(refuse("<?xml","<?xmk") && !cn::withRow("") && !cn::withRow(std::string(500,'\0')));
    for(size_t n=0;n<stock.size();n+=7) (void)cn::withRow(std::string_view(stock).substr(0,n)); // truncated: no crash
}
cn::View inLobby(ac6::lobby::Role role){
    cn::View v;v.role=role;v.lines={{L"",false,true},{L"WREN",true,true}};v.self=role==ac6::lobby::Role::Host?0:1;
    v.canChoose=v.canInvite=role==ac6::lobby::Role::Host;return v;
}
void waitsThenPlaces(){
    using S=cn::NativeRow::State;
    Game g;
    cn::NativeRow row;
    CHECK((row.tick(g,0)==cn::NativeRow::Status{S::Waiting,0}) && !g.writes);
    g.loadMenu();
    CHECK(row.tick(g,100).state==S::Waiting && !g.writes); // four looks a second
    CHECK(row.tick(g,250,{},true).state==S::Waiting && !g.writes); // the garage is on the screen: only looked at
    CHECK(row.tick(g,500).state==S::Placed && g.now().find("100003")!=std::string::npos);
    g.loadTexts();
    constexpr auto all=cn::NativeRow::kTexts;
    CHECK(all==16 && row.tick(g,750).texts==all);
    CHECK(g.shown(fmgs,100003)==L"COOP" && g.shown(fmgs,104005)==L"HOST LOBBY" && g.shown(fmgs,104006)==L"JOIN LOBBY" && g.shown(fmgs,104004)==L"READY" && g.shown(fmgs,104009)==L"REPLAY MISSION");
    CHECK(g.shown(fmgs+0x1000,100003)==L"フレンドとロビーに集まって、同じミッションに出撃します");
    CHECK(g.shown(fmgs,100005)==L"NEST" && g.shown(fmgs,102001).empty());
    const auto done=g.writes;
    CHECK(row.tick(g,1500).texts==all && row.tick(g,2600).texts==all && g.writes==done); // nothing to do: no writes
    // The lobby has changed: at once, and only the texts that are different.
    const auto view=inLobby(ac6::lobby::Role::Host);
    CHECK(row.tick(g,2601,view).texts==all && g.shown(fmgs,104005)==L"MEMBERS 2/4" && g.shown(fmgs,104006)==L"INVITE FRIEND" && g.shown(fmgs,100003)==L"COOP");
    CHECK(g.shown(fmgs+0x1000,100003)==L"ロビー 2/4　MISSION でミッションを選んでください" && g.writes>done && g.writes<done+2*all);
    CHECK(row.tick(g,2602).texts==all && g.shown(fmgs,104005)==L"HOST LOBBY");
    // The game loads its tables again on the way to the garage.
    g.loadTexts(fmgs+0x10000);
    CHECK(row.tick(g,3700).texts==all && g.shown(fmgs+0x10000,100003)==L"COOP");
    // ... and the menu text itself, after a language change.
    std::memcpy(g.at(text,g.stock.size()),g.stock.data(),g.stock.size());
    g.poke<uint32_t>(g.base()+cn::rva::Language,1);
    CHECK(row.tick(g,4800).state==S::Placed && cn::hasRow(g.now()));
    CHECK(g.shown(fmgs+0x10000,104005)==L"HOST LOBBY");
    CHECK(g.shown(fmgs+0x11000,104005)==L"Open a lobby that your Steam friends can join");
    row.restore(g);
    CHECK(g.now()==g.stock && g.shown(fmgs+0x10000,100003).empty() && g.shown(fmgs+0x10000,104002).empty());
    CHECK(g.shown(fmgs+0x10000,100005)==L"NEST");
}
struct Menu : Game {
    static constexpr uintptr_t man=0x7FF400200000,vec=0x7FF400210000,rail=0x7FF400220000,sub=0x7FF400230000,
        railRows=0x7FF400240000,subRows=0x7FF400250000,names=0x7FF400260000,
        missions=0x7FF400270000,missionRows=0x7FF400280000;
    Menu(){
        block(base()+cn::rva::MenuMan,8);block(man,0x600);block(vec,0x40);
        for(const auto w:{rail,sub,missions}){block(w,0x1000);poke<uint64_t>(w,base()+(w==missions?cn::rva::MissionWindow:cn::rva::ListWindow));}
        for(const auto a:{railRows,subRows,missionRows}) block(a,8*cn::off::Row_Stride);
        block(names,0x100);
        std::memcpy(at(names,34),L"01_GarageTopMenu",34);std::memcpy(at(names+0x80,34),L"01_GarageSubMenu",34);
        poke<uint64_t>(rail+cn::off::Win_Name,names);poke<uint64_t>(rail+cn::off::Win_RowArray,railRows);
        poke<uint64_t>(sub+cn::off::Win_Name,names+0x80);poke<uint64_t>(sub+cn::off::Win_RowArray,subRows);
        poke<uint64_t>(missions+cn::off::Win_RowArray,missionRows);
        poke<uint64_t>(vec,rail);poke<uint64_t>(vec+8,sub);poke<uint64_t>(vec+16,missions);
        rows(rail,{102002,100002,101001,104000,100005,100003,100004},0);
        rows(sub,{104005,104006,104007,104004,104002},0);rows(missions,{0,0},0);
        poke<uint64_t>(base()+cn::rva::MenuMan,man);
        open(1);
    }
    void open(unsigned n){poke<uint64_t>(man+cn::off::Menu_WindowsBegin,vec);poke<uint64_t>(man+cn::off::Menu_WindowsEnd,vec+8*n);}
    void rows(uintptr_t w,std::vector<int> ids,int at){
        const auto a=peek<uint64_t>(w+cn::off::Win_RowArray);
        for(size_t i=0;i<ids.size();++i) poke<int32_t>(a+i*cn::off::Row_Stride+cn::off::Row_Caption,ids[i]);
        poke<int32_t>(w+cn::off::Win_Rows,int(ids.size()));select(w,at);
    }
    void select(uintptr_t w,int at){poke<int32_t>(w+cn::off::Win_Selected,at);}
};
void selection(){
    using R=cn::Row;
    using F=std::optional<R>;
    CHECK(cn::lists(Game{}).empty() && cn::focus({})==F{});
    Menu g;
    auto now=[&]{return cn::focus(cn::lists(g));};
    CHECK(now()==F{} && cn::lists(g).size()==1);
    g.select(g.rail,5);
    CHECK(now()==F{R::Coop});
    g.open(2);
    CHECK(now()==F{R::First});
    g.select(g.sub,2);
    CHECK(now()==F{R::Mission});
    g.open(3);
    CHECK(now()==F{R::Mission} && cn::lists(g)[2].kind==cn::List::Kind::Missions);
    g.rows(g.sub,{104005,104006,104007,104009,104002},3);
    CHECK(now()==F{R::Replay}); // the list of the cleared ones
    g.open(2);
    CHECK(now()==F{R::Replay});
    g.open(3);g.rows(g.sub,{104005,104006,104007,104004,104002},2);
    g.select(g.sub,4);
    CHECK(now()==F{});       // a mission list that MISSION did not open
    g.open(2);
    CHECK(now()==F{R::Leave});
    g.select(g.sub,1);
    g.rows(g.rail,{102002,100002,100003,100004},2);
    CHECK(now()==F{R::Second}); // rows the story has not unlocked are missing
    g.select(g.rail,3);
    CHECK(now()==F{});       // OPERATION
    g.select(g.rail,2);g.rows(g.sub,{104001,104003,104010,102004},1);
    CHECK(now()==F{});
    g.rows(g.sub,{104005,104006},9);
    CHECK(now()==F{} && cn::lists(g).empty());
    g.select(g.sub,1);
    CHECK(now()==F{R::Second});
    g.poke<uint16_t>(g.names+0x80+32,'s');
    CHECK(now()==F{});       // a layout whose name only starts the same
    g.poke<uint16_t>(g.names+0x80+32,0);
    CHECK(now()==F{R::Second});
    g.poke<uint64_t>(g.sub,0x140001000);
    CHECK(now()==F{});       // another kind of window on top
    g.open(17);
    CHECK(cn::lists(g).empty() && !g.writes);
}
void missionNames(){
    Game g;
    g.loadTexts();
    CHECK(cn::missionName(g,7970).empty());
    const auto f=0x7FF400180000;
    g.block(f,0x400);
    g.poke<uint32_t>(f+cn::off::Fmg_One,1);g.poke<uint32_t>(f+cn::off::Fmg_Groups,2);g.poke<uint64_t>(f+cn::off::Fmg_Offsets,f+0x100);
    g.poke(f+cn::off::Fmg_Group,std::array<uint32_t,4>{0,7920,7920,0});g.poke(f+cn::off::Fmg_Group+16,std::array<uint32_t,4>{1,7970,7971,0});
    g.poke<uint64_t>(f+0x100+8,0x300);
    std::memcpy(g.at(f+0x300,16),L"MISSION",16);
    g.poke<uint64_t>(array+8*cn::kMissionNames,f);
    CHECK(cn::missionName(g,7970)==L"MISSION" && cn::missionName(g,7971).empty() && cn::missionName(g,7920).empty());
    CHECK(cn::missionName(g,1).empty() && cn::missionName(g,0).empty() && cn::missionName(g,-5).empty());
}
// The parsed menu: nodes with name and value pairs, and the function object of
// the COOP row that leads to it.
struct Tree : Menu {
    static constexpr uintptr_t object=0x7FF400300000;
    uintptr_t top=0x7FF400310000;
    std::array<uintptr_t,2> words{};
    uintptr_t make(size_t n){const auto a=top;block(a,n);top+=(n+0xFF)&~size_t(0xFF);return a;}
    void string(uintptr_t a,std::wstring_view s,uintptr_t* where=nullptr){
        poke<uint64_t>(a+cn::off::Str_Size,s.size());poke<uint64_t>(a+cn::off::Str_Cap,s.size()<8?7:s.size());
        auto to=a+cn::off::Str_Text;
        if(s.size()>=8){to=make(s.size()*2+2);poke<uint64_t>(a+cn::off::Str_Text,to);}
        std::memcpy(at(to,s.size()*2),s.data(),s.size()*2);
        if(where) *where=to;
    }
    uintptr_t node(std::wstring_view id,std::wstring_view word,uintptr_t* where=nullptr){
        const auto n=make(0x100),a=make(2*cn::off::Attr_Stride);
        poke<uint64_t>(n+cn::off::Node_Attrs,a);poke<uint64_t>(n+cn::off::Node_Attrs+8,a+2*cn::off::Attr_Stride);
        string(a,L"captionID");string(a+cn::off::Attr_Value,id);
        string(a+cn::off::Attr_Stride,L"grayout");string(a+cn::off::Attr_Stride+cn::off::Attr_Value,word,where);
        return n;
    }
    explicit Tree(std::wstring_view word=L"eventFlag/9999?value=0",std::wstring_view last=L"104002"){
        const auto group=node(L"100003",L""),a=node(L"104006",word,&words[0]),b=node(last,L"eventFlag/9999?value=0",&words[1]);
        poke<uint64_t>(group+cn::off::Node_Child,a);poke<uint64_t>(a+cn::off::Node_Next,b);
        block(object,16);poke<uint64_t>(object,base()+cn::rva::RowDecide);poke<uint64_t>(object+8,group);
        poke<uint64_t>(railRows+5*cn::off::Row_Stride+cn::off::Row_Decide,object);
    }
    std::wstring grey() const {return {peek<wchar_t>(words[0]+42),peek<wchar_t>(words[1]+42)};}
};
void greyRows(){
    Tree g;
    cn::View s;s.role=ac6::lobby::Role::Opening;s.page=cn::Page::Main;
    CHECK(cn::show(g,cn::lists(g),s)==2 && g.grey()==L"01");
    s.role=ac6::lobby::Role::None;
    CHECK(cn::show(g,cn::lists(g),s)==2 && g.grey()==L"10");
    {   // Only looking for the row that does nothing changes nothing.
        Tree t(L"eventFlag/9999?value=0",L"104004");                 // READY: LEAVE LOBBY has the question behind it
        uintptr_t none{};const auto w=t.writes,h=g.writes;(void)cn::show(t,cn::lists(t),inLobby(ac6::lobby::Role::Host),&none,false);CHECK(none && none!=Tree::object && t.writes==w);
        none=0;(void)cn::show(g,cn::lists(g),inLobby(ac6::lobby::Role::Host),&none,false);CHECK(!none && g.writes==h);
    }
    s=inLobby(ac6::lobby::Role::Guest);
    CHECK(cn::show(g,cn::lists(g),s)==2 && g.grey()==L"01");
    s=inLobby(ac6::lobby::Role::Host);
    const auto before=g.writes;
    g.open(2); // also while the list is open
    CHECK(cn::show(g,cn::lists(g),s)==2 && g.grey()==L"11" && g.writes==before+1 && cn::show(g,cn::lists(g),s)==2 && g.writes==before+1);
    // The rows of the open list have a copy of the condition, which decides the colour at once.
    const auto condition=g.make(0x40);
    g.rows(g.sub,{104005,104006,104007,104004,104002},0);
    g.poke<uint64_t>(g.subRows+cn::off::Row_Stride+cn::off::Row_Decide,Tree::object);
    g.poke<uint64_t>(g.subRows+cn::off::Row_Stride+cn::off::Row_Grey,condition);
    g.poke<uint64_t>(condition,g.base()+cn::rva::FlagCondition);g.poke<int32_t>(condition+cn::off::Cond_Flag,9999);
    const auto live=[&]{(void)cn::show(g,cn::lists(g),s);return g.peek<uint8_t>(condition+cn::off::Cond_Wanted);};
    CHECK(live()==1);s.canInvite=false;CHECK(live()==0);s.canInvite=true;CHECK(live()==1);
    g.poke<int32_t>(condition+cn::off::Cond_Flag,3135);s.canInvite=false;CHECK(live()==1); // another condition stays
    s.canInvite=true;
    Tree other(L"eventFlag/3135?value=0"); // a condition that is not ours stays
    CHECK(cn::show(other,cn::lists(other),s)==1 && other.grey()==L"01");
    CHECK(cn::show(g,{},s)==0);
    g.poke<uint64_t>(Tree::object+8,0);
    CHECK(cn::show(g,cn::lists(g),s)==0);
}
// The game's side of a row function: std::function's hidden table and object.
struct Fn { void** table; uintptr_t node; }; // for a mission: its number in the low half of the second word
unsigned stockCalls,stockCopies,missionCalls,greyCopies;
uintptr_t calledNode;
void* gCopy(void* self,void* where){++stockCopies;auto* f=static_cast<Fn*>(where);*f=*static_cast<Fn*>(self);return f;}
uintptr_t askNode,built;                                        // the row with the question behind it, and the chain the game makes for it
void* gCall(void* self,void* a,void* b,void*){
    ++stockCalls;calledNode=static_cast<Fn*>(self)->node;CHECK(b==reinterpret_cast<void*>(7));
    if(askNode && calledNode==askNode) *static_cast<uintptr_t*>(a)=built;
    return a;
}
void* gMission(void*,void*,void*,void*){++missionCalls;return nullptr;} // would open the briefing
bool mayAsk;unsigned greyCalls;
void* gGrey(void* self,void* a,void*,void*){CHECK(mayAsk);++greyCalls;calledNode=static_cast<Fn*>(self)->node;return a;} // asks the condition again
void* gGreyCopy(void* self,void* where){++greyCopies;return gCopy(self,where);}
void* gOther(){return nullptr;}
void* gTable[6]{reinterpret_cast<void*>(gCopy),reinterpret_cast<void*>(gCopy),reinterpret_cast<void*>(gCall),
    reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther)};
// The function object behind YES of the game's question, as a table: it must never be called.
void* gYesCopy(void*,void* where){auto* f=static_cast<Fn*>(where);f->table=nullptr;return f;}
void gGoHome(void*){CHECK(!"the game's own YES");}
void* gYes[6]{reinterpret_cast<void*>(gYesCopy),reinterpret_cast<void*>(gYesCopy),reinterpret_cast<void*>(gGoHome),
    reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther)};
void* gMissions[6]{reinterpret_cast<void*>(gCopy),reinterpret_cast<void*>(gCopy),reinterpret_cast<void*>(gMission),
    reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther)};
void* gConditions[6]{reinterpret_cast<void*>(gGreyCopy),reinterpret_cast<void*>(gGreyCopy),reinterpret_cast<void*>(gGrey),
    reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther)};
constexpr int kFns=12;
struct Real final : Menu { // the function objects are real memory of this process
    Fn* fn;
    explicit Real(Fn* f):fn(f){block(base()+cn::rva::RowDecide,48);std::memcpy(at(base()+cn::rva::RowDecide,48),gTable,48);
        block(base()+cn::rva::MissionDecide,48);std::memcpy(at(base()+cn::rva::MissionDecide,48),gMissions,48);
        block(base()+ac6::coopask::rva::Yes,48);std::memcpy(at(base()+ac6::coopask::rva::Yes,48),gYes,48);
        block(base()+cn::rva::GreyRowDecide,48);std::memcpy(at(base()+cn::rva::GreyRowDecide,48),gConditions,48);}
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        if(a>=reinterpret_cast<uintptr_t>(fn) && a+n<=reinterpret_cast<uintptr_t>(fn+kFns)){std::memcpy(out,reinterpret_cast<void*>(a),n);return true;}
        return Fake::read(a,out,n);
    }
};
void presses(){
    using R=cn::Row;
    using P=cn::Presses::Press;
    using F=std::optional<P>;
    // The table address the game's objects start with is the image's.
    alignas(16) Fn fn[kFns]{};
    Real g(fn);
    const auto stock=reinterpret_cast<void**>(g.base()+cn::rva::RowDecide),briefing=reinterpret_cast<void**>(g.base()+cn::rva::MissionDecide);
    for(int i=0;i<kFns;++i) fn[i]={i<7?stock:briefing,i<7?uintptr_t(0x7FF400300000+0x100*i):0xABCD00000000u+(i==7?7970:7920)};
    const auto condition=reinterpret_cast<void**>(g.base()+cn::rva::GreyRowDecide);
    for(int i=1;i<5;++i) fn[i].table=condition; // the rows with a grayout condition
    fn[9]={condition,0x7FF400300900};fn[10]={stock,0x7FF400300A00};fn[11]={stock,0x7FF400300B00}; // MISSION of OPERATION, AC TEST, ARENA
    g.rows(g.sub,{104005,104006,104007,104004,104002,104001},0);
    auto give=[&](uintptr_t rows,int row,int f){g.poke<uint64_t>(rows+row*cn::off::Row_Stride+cn::off::Row_Decide,reinterpret_cast<uint64_t>(fn+f));};
    for(int i=0;i<6;++i) give(g.subRows,i,i);
    for(int i=0;i<2;++i) give(g.missionRows,i,7+i);
    cn::Presses p;
    cn::View view;
    g.select(g.rail,5);
    auto watch=[&]{return p.watch(g,cn::lists(g),view);};
    CHECK(watch()==0 && fn[0].table==stock); // the group is closed
    g.select(g.sub,2);g.open(3);
    CHECK(watch()==0 && fn[7].table==briefing); // no row without a url is known yet: nothing is taken over
    g.open(2);
    CHECK(watch()==5 && watch()==5);
    CHECK(fn[0].table!=stock && fn[1].table!=condition && fn[0].table!=fn[1].table && fn[5].table==stock);
    using Copy=void*(*)(void*,void*);using Call=void*(*)(void*,void*,void*,void*);
    auto pressRow=[&](Fn& f){ // what the game does: copies the object every frame, calls the copy
        Fn copy{};
        CHECK(reinterpret_cast<Copy>(f.table[0])(&f,&copy)==&copy && copy.node==f.node && copy.table==f.table);
        CHECK(reinterpret_cast<Call>(copy.table[2])(&copy,&copy,reinterpret_cast<void*>(7),nullptr)==&copy);
    };
    CHECK(p.take()==F{});
    pressRow(fn[1]);
    CHECK(stockCalls==1 && stockCopies==1 && greyCopies==1 && calledNode==fn[1].node && p.take()==F(P{R::Second}) && p.take()==F{});
    pressRow(fn[0]);pressRow(fn[0]);
    CHECK(stockCalls==3 && p.take()==F(P{R::First}) && p.take()==F(P{R::First}) && p.take()==F{});
    // MISSION opens the game's list for the host only.
    pressRow(fn[2]);
    CHECK(calledNode==fn[3].node && p.take()==F(P{R::Mission}));
    view=inLobby(ac6::lobby::Role::Host);
    CHECK(watch()==5);
    pressRow(fn[2]);pressRow(fn[3]);
    CHECK(p.take()==F(P{R::Mission}) && p.take()==F(P{R::Ready}) && p.take()==F{} && calledNode==fn[3].node);
    pressRow(fn[2]);
    CHECK(calledNode==fn[2].node && p.take()==F(P{R::Mission}));
    // The mission list on top of it.
    g.open(3);
    CHECK(watch()==2 && watch()==2 && fn[7].table==fn[8].table && fn[7].table!=briefing);
    const auto end=[&](int i)->int32_t&{return *reinterpret_cast<int32_t*>(g.at(g.missionRows+i*cn::off::Row_Stride+cn::off::Row_End,4));};
    CHECK(end(0)==2 && end(1)==2); // the list closes after the choice
    const auto before=stockCalls;
    pressRow(fn[7]);
    CHECK(!missionCalls && stockCalls==before+1 && calledNode==fn[3].node); // runs READY's empty function, never the briefing
    CHECK(p.take()==F(P{R::Mission,7970}) && p.take()==F{});
    pressRow(fn[7]);pressRow(fn[8]);
    CHECK(p.take()==F(P{R::Mission,7920}) && p.take()==F{}); // the last one counts
    // The same list from OPERATION is the game's own.
    fn[7].table=fn[8].table=briefing;
    end(0)=end(1)=0;
    g.select(g.rail,6);
    CHECK(watch()==0 && fn[7].table==briefing && !end(0) && !end(1));
    g.select(g.rail,5);g.open(2);
    {   // In a lobby the game's own sorties do nothing; the assembly and AC TEST do what they did.
        give(g.railRows,3,11);g.select(g.rail,6);g.rows(g.sub,{104001,102004},0);give(g.subRows,0,9);give(g.subRows,1,10);
        CHECK(watch()==0 && p.watched()==2 && fn[10].table==stock && !p.barred());
        const auto calls=stockCalls;
        pressRow(fn[9]);CHECK(p.barred() && !p.barred() && calledNode==fn[3].node && stockCalls==calls+1);
        pressRow(fn[11]);CHECK(p.barred() && calledNode==fn[3].node);
        CHECK(!p.barred() && fn[10].table==stock && p.take()==F{});   // still the game's own table, which is no memory here
        // Out of the lobby, in the list that is still open: what the game does itself.
        view={};CHECK(watch()==0 && !p.watched());mayAsk=true;
        pressRow(fn[9]);CHECK(!p.barred() && calledNode==fn[9].node && greyCalls==1);
        pressRow(fn[11]);CHECK(!p.barred() && calledNode==fn[11].node);mayAsk=false;
        view=inLobby(ac6::lobby::Role::Host);
        g.select(g.rail,5);g.rows(g.sub,{104005,104006,104007,104004,104002,104001},0);for(int i=0;i<6;++i) give(g.subRows,i,i);
    }
    {   // The host of a lobby chooses from the game's own REPLAY MISSION, too: the list opens, and its missions go to the lobby.
        auto fresh=[&]{fn[7].table=fn[8].table=briefing;end(0)=end(1)=0;};
        fn[9]={condition,0x7FF400300900};fn[10]={condition,0x7FF400300A00};
        g.select(g.rail,6);g.rows(g.sub,{104003,104010},0);give(g.subRows,0,9);give(g.subRows,1,10);fresh();
        CHECK(watch()==0 && p.watched()==3);mayAsk=true;                                   // these two and ARENA
        auto calls=greyCalls;
        pressRow(fn[9]);CHECK(!p.barred() && calledNode==fn[9].node && greyCalls==calls+1);
        pressRow(fn[10]);CHECK(p.barred() && calledNode==fn[3].node && greyCalls==calls+1); // TRAINING stays shut
        g.open(3);
        CHECK(watch()==2 && fn[7].table!=briefing && end(0)==2 && end(1)==2);
        pressRow(fn[8]);
        CHECK(!missionCalls && calledNode==fn[3].node && p.take()==F(P{R::Replay,7920}) && p.take()==F{} && !p.barred());
        fresh();g.poke<int32_t>(g.missions+cn::off::Win_Rows,70);
        CHECK(watch()==2);                                                                 // a long list is a list, too
        g.poke<int32_t>(g.missions+cn::off::Win_Rows,2);
        fresh();g.select(g.sub,1);CHECK(watch()==0 && fn[7].table==briefing && !end(0));   // the list of TRAINING
        g.select(g.sub,0);
        // For a guest the row does nothing. A list that was open before the lobby was there is not the guest's to choose from.
        view=inLobby(ac6::lobby::Role::Guest);
        CHECK(watch()==0 && fn[7].table==briefing);
        g.open(2);CHECK(watch()==0);
        pressRow(fn[9]);CHECK(p.barred() && calledNode==fn[3].node && greyCalls==calls+1);
        // Without a lobby all of it is the game's own.
        view={};CHECK(watch()==0);
        pressRow(fn[9]);CHECK(!p.barred() && calledNode==fn[9].node && greyCalls==calls+2);
        g.open(3);CHECK(watch()==0 && fn[7].table==briefing && p.take()==F{});
        mayAsk=false;view=inLobby(ac6::lobby::Role::Host);g.open(2);
        // REPLAY MISSION of the COOP list: the same list, for the host only, and the press says which row it was.
        fn[9]={condition,0x7FF400300900};
        g.select(g.rail,5);g.rows(g.sub,{104009,104002},0);give(g.subRows,0,9);give(g.subRows,1,4);
        CHECK(watch()==2 && fn[9].table!=condition);
        pressRow(fn[9]);CHECK(calledNode==fn[9].node && p.take()==F(P{R::Replay}) && p.take()==F{});
        g.open(3);CHECK(watch()==2 && end(0)==2);
        pressRow(fn[7]);g.open(2);CHECK(watch()==2 && !missionCalls && p.take()==F(P{R::Replay,7970}) && p.take()==F{}); // the list is closed by then
        view=inLobby(ac6::lobby::Role::Guest);CHECK(watch()==2);
        pressRow(fn[9]);CHECK(calledNode==fn[3].node && p.take()==F(P{R::Replay}));
        view=inLobby(ac6::lobby::Role::Host);
        g.select(g.rail,5);g.rows(g.sub,{104005,104006,104007,104004,104002,104001},0);for(int i=0;i<6;++i) give(g.subRows,i,i);
    }
    fn[0].node+=8; // the memory now belongs to another row: the game's call still runs, no press
    pressRow(fn[0]);
    CHECK(p.take()==F{});
    fn[0]={reinterpret_cast<void**>(0x140001000),5}; // something else at that address stays as it is
    CHECK(watch()==4 && fn[0].table==reinterpret_cast<void**>(0x140001000));
}
// The game's chain of jobs, { { window, call of YES }, wait }, inside the row's own chain, at 1.09.0.0's offsets.
struct Chain {
    std::map<std::string,std::vector<uint8_t>> at;
    uintptr_t base;
    explicit Chain(uintptr_t b):base(b){
        for(const char* n:{"row","all","ask","window","call","holder","wait"}) at[n]=std::vector<uint8_t>(0x80);
        poke<uint64_t>("window",0,base+0x1230);
        poke<uint64_t>("call",0,base+ac6::coopask::rva::Call);poke<uint64_t>("call",0x48,p("holder"));
        poke<uint64_t>("holder",0,base+ac6::coopask::rva::Holder);poke<uint64_t>("holder",8,base+ac6::coopask::rva::Yes);poke<uint64_t>("holder",0x40,p("holder")+8);
        poke<uint64_t>("wait",0,base+ac6::coopask::rva::Wait);poke("wait",0x14,99.f);
        chain("ask",{"window","call"});chain("all",{"ask","wait"});chain("row",{"all"});
    }
    uintptr_t p(const char* n){return reinterpret_cast<uintptr_t>(at[n].data());}
    template<class T> void poke(const char* n,size_t o,T v){std::memcpy(at[n].data()+o,&v,sizeof(T));}
    template<class T> T peek(const char* n,size_t o){T v;std::memcpy(&v,at[n].data()+o,sizeof(T));return v;}
    void chain(const char* n,std::vector<const char*> jobs){
        poke<uint64_t>(n,0,base+ac6::coopask::rva::Chain);poke<uint64_t>(n,0x60,jobs.size());
        for(size_t i=0;i<jobs.size();++i) poke<uint64_t>(n,0x18+8*i,p(jobs[i]));
    }
    bool untouched(){return peek<uint64_t>("holder",8)==base+ac6::coopask::rva::Yes && peek<float>("wait",0x14)==99.f;}
};
struct Here final : mem::Memory {                                // this process, with the game's base
    bool read(uintptr_t a,void* o,size_t n) const noexcept override {return mem::process().read(a,o,n);}
    bool write(uintptr_t a,const void* i,size_t n) const noexcept override {return mem::process().write(a,i,n);}
    uintptr_t base() const noexcept override {return 0x140000000;}
};
void question(){
    const Here m;int ours=0;
    {   Chain c(m.base());CHECK(ac6::coopask::take(m,c.p("row"),&ours) && c.peek<uint64_t>("holder",8)==reinterpret_cast<uint64_t>(&ours) && c.peek<float>("wait",0x14)==0);
        CHECK(!ac6::coopask::take(m,c.p("row"),&ours)); }         // it is no longer the game's
    const auto refuses=[&](auto change){Chain c(m.base());change(c);const auto before=c.at;const bool no=!ac6::coopask::take(m,c.p("row"),&ours);return no && c.at==before;};
    CHECK(refuses([](Chain& c){c.chain("all",{"ask"});}));       // no wait: another question than the one we know
    CHECK(refuses([](Chain& c){c.chain("all",{"ask","wait","wait"});}));
    CHECK(refuses([](Chain& c){c.chain("ask",{"window"});}));
    CHECK(refuses([](Chain& c){c.chain("ask",{"window","call","call"});}));
    CHECK(refuses([](Chain& c){c.poke("wait",0x14,3.f);}));
    CHECK(refuses([&](Chain& c){c.poke<uint64_t>("holder",8,m.base()+0x390C1F0);}));   // YES of another function
    CHECK(refuses([&](Chain& c){c.poke<uint64_t>("holder",0,m.base()+8);}));
    CHECK(refuses([](Chain& c){c.poke<uint64_t>("holder",0x40,c.p("wait"));}));
    CHECK(refuses([](Chain& c){c.poke<uint64_t>("all",0x60,9);}));
    CHECK(refuses([](Chain& c){c.chain("ask",{"window","call","row"});}));            // a ring
    CHECK(!ac6::coopask::take(m,0,&ours) && !ac6::coopask::take(m,16,&ours));

    // The row in the garage. What the add-on writes to is this process's own memory, so the chains have its base.
    using R=cn::Row;using P=cn::Presses::Press;using F=std::optional<P>;
    alignas(16) Fn fn[kFns]{};Real g(fn);
    const auto condition=reinterpret_cast<void**>(g.base()+cn::rva::GreyRowDecide);
    fn[0]={condition,0x7FF400300000};fn[1]={condition,0x7FF400300100};
    g.rows(g.sub,{104004,104002},1);
    for(int i=0;i<2;++i) g.poke<uint64_t>(g.subRows+i*cn::off::Row_Stride+cn::off::Row_Decide,reinterpret_cast<uint64_t>(fn+i));
    g.select(g.rail,5);g.open(2);
    using Copy=void*(*)(void*,void*);using Call=void*(*)(void*,void*,void*,void*);
    uintptr_t given[2]{};
    const auto press=[&]{Fn copy{};reinterpret_cast<Copy>(fn[1].table[0])(fn+1,&copy);given[0]=0;reinterpret_cast<Call>(copy.table[2])(&copy,given,reinterpret_cast<void*>(7),nullptr);};
    cn::Presses p;while(p.take()){}
    askNode=fn[1].node;
    for(const auto role:{ac6::lobby::Role::Host,ac6::lobby::Role::Guest}){
        auto view=inLobby(role);p.question(true);CHECK(p.watch(g,cn::lists(g),view)==2);
        Chain c(mem::process().base());built=c.p("row");
        const auto asked=cn::press::asked.load();
        press();
        CHECK(calledNode==askNode && given[0]==built && cn::press::asked==asked+1 && p.take()==F{});   // the window stands, nothing has happened
        // NO, and back: the chain ends in the window, YES is never called. The menu lets go of it.
        CHECK(p.take()==F{} && c.peek<float>("wait",0x14)==0);
        // YES: the game copies the object where it likes and calls the copy.
        Chain d(mem::process().base());built=d.p("row");press();
        void** yes=reinterpret_cast<void**>(d.peek<uint64_t>("holder",8));Fn there{};
        CHECK(reinterpret_cast<Copy>(yes[0])(d.at["holder"].data()+8,&there)==&there && there.table==yes);
        reinterpret_cast<void(*)(void*)>(there.table[2])(&there);
        CHECK(p.take()==F(P{R::Leave}) && p.take()==F{});
        // On another page the row is BACK, and without the text nobody is asked: at once, and not by the game's function.
        view.page=cn::Page::Voices;(void)p.watch(g,cn::lists(g),view);press();CHECK(calledNode==fn[0].node && p.take()==F(P{R::Leave}));
        view.page=cn::Page::Main;p.question(false);(void)p.watch(g,cn::lists(g),view);press();CHECK(calledNode==fn[0].node && p.take()==F(P{R::Leave}) && p.take()==F{});
    }
    {   // The game builds something else: it is thrown away as the game does it, and the pilot leaves without a question.
        static int gone;gone=0;static void (*const table[1])(uintptr_t){[](uintptr_t){++gone;}};
        struct {const void* t;long owners;uint8_t rest[0x70];} odd{table,2,{}};
        p.question(true);auto view=inLobby(ac6::lobby::Role::Host);(void)p.watch(g,cn::lists(g),view);built=reinterpret_cast<uintptr_t>(&odd);
        const auto unknown=cn::press::unknown.load();
        press();CHECK(!gone && odd.owners==1 && calledNode==fn[0].node && p.take()==F(P{R::Leave}) && p.take()==F{} && cn::press::unknown==unknown+1);
        press();CHECK(gone==1 && !odd.owners && p.take()==F(P{R::Leave}));
    }
    {   // Without a lobby, and without a row that does nothing, the function behind the row never runs.
        built=0;(void)p.watch(g,cn::lists(g),cn::View{});press();CHECK(calledNode==fn[0].node && p.take()==F(P{R::Leave}));
        const auto known=cn::press::nothing.exchange(0);
        fn[1]={condition,askNode};g.rows(g.sub,{104002},0);g.poke<uint64_t>(g.subRows+cn::off::Row_Decide,reinterpret_cast<uint64_t>(fn+1));
        CHECK(p.watch(g,cn::lists(g),inLobby(ac6::lobby::Role::Host))==0 && fn[1].table==condition);
        cn::press::nothing=known;
    }
    askNode=0;
}
void questionText(){                                             // the text of it, in the game's own table of such texts
    for(const uint32_t language:{0u,1u}){
        Game g(language);g.loadMenu();g.loadTexts();
        cn::NativeRow row;uint64_t ms=1000;
        const auto step=[&](ac6::lobby::Role r){(void)row.tick(g,ms+=5000,r==ac6::lobby::Role::None?cn::View{}:inLobby(r));return row.asks();};
        CHECK(!step(ac6::lobby::Role::Host));                    // there is no such table
        const uintptr_t f=fmgs+0x4000;const auto make=[&](uintptr_t f,uint64_t there){
            g.block(f,0x800);g.poke<uint32_t>(f+cn::off::Fmg_One,1);g.poke<uint32_t>(f+cn::off::Fmg_Groups,1);g.poke<uint64_t>(f+cn::off::Fmg_Offsets,f+0x100);
            g.poke(f+cn::off::Fmg_Group,std::array<uint32_t,4>{0,120001,120050,0});g.poke<uint64_t>(f+0x100+49*8,0x700);g.poke<uint64_t>(f+0x100+14*8,there);
            g.poke<uint64_t>(array+8*204,f);};
        const auto shown=[&](uintptr_t f)->std::wstring{const auto o=g.peek<uint64_t>(f+0x100+14*8);return o?reinterpret_cast<const wchar_t*>(f+o):L"";};
        make(f,0);
        CHECK(step(ac6::lobby::Role::Host) && shown(f)==(language?L"Disband the lobby?":L"ロビーを解散します\nよろしいですか？"));
        CHECK(step(ac6::lobby::Role::Guest) && shown(f)==(language?L"Leave the lobby?":L"ロビーから退出します\nよろしいですか？"));
        make(f+0x1000,0);CHECK(step(ac6::lobby::Role::Guest) && !shown(f+0x1000).empty());   // the game has loaded its texts anew
        row.restore(g);CHECK(!row.asks() && shown(f+0x1000).empty());
        make(f+0x2000,0x700);CHECK(!step(ac6::lobby::Role::Host) && g.peek<uint64_t>(f+0x2000+0x100+14*8)==0x700);   // a text of the game stays
    }
}
void leavesOthersAlone(){
    using S=cn::NativeRow::State;
    { // a text that is already there is not ours
        Game g;g.loadMenu();g.loadTexts();
        g.poke<uint64_t>(fmgs+0x100+3*8,0x300);
        cn::NativeRow row;
        CHECK(row.tick(g,0).texts==cn::NativeRow::kTexts-1 && g.shown(fmgs,100003)==L"NEST");
        row.restore(g);
        CHECK(g.shown(fmgs,100003)==L"NEST");
    }
    { // another mod's menu
        Game g;const auto i=g.stock.find("<NullCmd/>");g.stock.replace(i,10,"<OtherRow>");g.loadMenu();
        cn::NativeRow row;
        CHECK(row.tick(g,0).state==S::Refused && g.now()==g.stock && !g.writes);
    }
    { // another version of the game
        Game g;g.loadMenu();g.loadTexts();
        *g.at(g.base()+mem::kSignatures[0].rva,1)^=0xFF;
        cn::NativeRow row;
        CHECK(row.tick(g,0).state==S::Waiting && !g.writes);
        *g.at(g.base()+mem::kSignatures[0].rva,1)^=0xFF; // the image was still being unpacked
        CHECK(row.tick(g,5000).state==S::Placed);
    }
    { // memory that cannot be written
        Game g;g.loadMenu();g.loadTexts();g.readOnly=true;
        cn::NativeRow row;
        CHECK((row.tick(g,0)==cn::NativeRow::Status{S::Refused,0}));
    }
    { // garbage pointers
        Game g;g.loadMenu();g.loadTexts();
        g.poke<uint64_t>(second+cn::off::Res_Data,3);g.poke<uint64_t>(array+8*captionCategory,0x7FF499999990);
        g.poke<uint64_t>(first+cn::off::Res_Next,first);
        cn::NativeRow row;
        CHECK(row.tick(g,0).state==S::Waiting);
    }
}
}
int main(){
    xml();
    waitsThenPlaces();
    selection();
    missionNames();
    greyRows();
    presses();
    question();
    questionText();
    leavesOthersAlone();
    std::puts("native COOP rows: menu text, captions, grey rows, selection, presses, missions, the question before leaving, restore and refusals ok");
}
