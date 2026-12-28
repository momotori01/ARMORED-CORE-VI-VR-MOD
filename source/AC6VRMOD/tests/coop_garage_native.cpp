// The native COOP row of coop_garage_native.hpp on a fake address space. The
// menu text and the tables are made up here with the structure of the game's.
#include "coop_garage_native.hpp"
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
    s.append(600,'c');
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
    CHECK(changed && changed->size()==stock.size() && cn::hasRow(*changed));
    CHECK(changed->find("NullCmd")==std::string::npos && changed->find("<!--")==std::string::npos);
    const auto nest=changed->find("captionID=\"100005\""),coop=changed->find("captionID=\"100003\""),sortie=changed->find("captionID=\"100004\"");
    CHECK(nest<coop && coop<sortie && changed->ends_with("</MenuLauncher>"));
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
    CHECK(refuse(std::string(600,'c'),"c"));            // no room for the row
    CHECK(refuse("<?xml","<?xmk") && !cn::withRow("") && !cn::withRow(std::string(500,'\0')));
    for(size_t n=0;n<stock.size();n+=7) (void)cn::withRow(std::string_view(stock).substr(0,n)); // truncated: no crash
}
void waitsThenPlaces(){
    using S=cn::NativeRow::State;
    Game g;
    cn::NativeRow row;
    CHECK((row.tick(g,0)==cn::NativeRow::Status{S::Waiting,0}) && !g.writes);
    g.loadMenu();
    CHECK(row.tick(g,100).state==S::Waiting && !g.writes); // four looks a second
    CHECK(row.tick(g,250).state==S::Placed && g.now().find("100003")!=std::string::npos);
    g.loadTexts();
    CHECK(row.tick(g,500).texts==6);
    CHECK(g.shown(fmgs,100003)==L"COOP" && g.shown(fmgs,104005)==L"CREATE SQUAD" && g.shown(fmgs,104006)==L"ACCEPT INVITE");
    CHECK(g.shown(fmgs+0x1000,100003)==L"フレンドと協力してミッションに出撃します");
    CHECK(g.shown(fmgs,100005)==L"NEST" && g.shown(fmgs,102001).empty());
    const auto done=g.writes;
    CHECK(row.tick(g,1500).texts==6 && row.tick(g,2600).texts==6 && g.writes==done); // nothing to do: no writes
    // The game loads its tables again on the way to the garage.
    g.loadTexts(fmgs+0x10000);
    CHECK(row.tick(g,3700).texts==6 && g.shown(fmgs+0x10000,100003)==L"COOP");
    // ... and the menu text itself, after a language change.
    std::memcpy(g.at(text,g.stock.size()),g.stock.data(),g.stock.size());
    g.poke<uint32_t>(g.base()+cn::rva::Language,1);
    CHECK(row.tick(g,4800).state==S::Placed && cn::hasRow(g.now()));
    CHECK(g.shown(fmgs+0x10000,104005)==L"CREATE SQUAD");
    CHECK(g.shown(fmgs+0x11000,104005)==L"Create a squad and invite Steam friends");
    // Row names have to stay in the glyphs of the menu font.
    for(const auto id:cn::kRows) for(const bool ja:{false,true})
        for(const wchar_t* c=cn::label(id,ja).caption;*c;++c) CHECK((*c>=L'A' && *c<=L'Z') || *c==L' ');
    row.restore(g);
    CHECK(g.now()==g.stock && g.shown(fmgs+0x10000,100003).empty() && g.shown(fmgs+0x10000,104006).empty());
    CHECK(g.shown(fmgs+0x10000,100005)==L"NEST");
}
struct Menu : Game {
    static constexpr uintptr_t man=0x7FF400200000,vec=0x7FF400210000,rail=0x7FF400220000,sub=0x7FF400230000,
        railRows=0x7FF400240000,subRows=0x7FF400250000,names=0x7FF400260000;
    Menu(){
        block(base()+cn::rva::MenuMan,8);block(man,0x600);block(vec,0x40);
        for(const auto w:{rail,sub}){block(w,0x1000);poke<uint64_t>(w,base()+cn::rva::ListWindow);}
        for(const auto a:{railRows,subRows}) block(a,8*cn::off::Row_Stride);
        block(names,0x100);
        std::memcpy(at(names,34),L"01_GarageTopMenu",34);std::memcpy(at(names+0x80,34),L"01_GarageSubMenu",34);
        poke<uint64_t>(rail+cn::off::Win_Name,names);poke<uint64_t>(rail+cn::off::Win_RowArray,railRows);
        poke<uint64_t>(sub+cn::off::Win_Name,names+0x80);poke<uint64_t>(sub+cn::off::Win_RowArray,subRows);
        poke<uint64_t>(vec,rail);poke<uint64_t>(vec+8,sub);
        rows(rail,{102002,100002,101001,104000,100005,100003,100004},0);
        rows(sub,{104005,104006},0);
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
    using F=cn::Focus;
    CHECK(cn::lists(Game{}).empty() && cn::focus({})==F::None);
    Menu g;
    auto now=[&]{return cn::focus(cn::lists(g));};
    CHECK(now()==F::None && cn::lists(g).size()==1);
    g.select(g.rail,5);
    CHECK(now()==F::Row);
    g.open(2);
    CHECK(now()==F::Create);
    g.select(g.sub,1);
    CHECK(now()==F::Accept);
    g.rows(g.rail,{102002,100002,100003,100004},2);
    CHECK(now()==F::Accept); // rows the story has not unlocked are missing
    g.select(g.rail,3);
    CHECK(now()==F::None);   // OPERATION
    g.select(g.rail,2);g.rows(g.sub,{104001,104003,104010,102004},1);
    CHECK(now()==F::None);
    g.rows(g.sub,{104005,104006},9);
    CHECK(now()==F::None && cn::lists(g).empty());
    g.select(g.sub,1);
    CHECK(now()==F::Accept);
    g.poke<uint16_t>(g.names+0x80+32,'s');
    CHECK(now()==F::None);   // a layout whose name only starts the same
    g.poke<uint16_t>(g.names+0x80+32,0);
    CHECK(now()==F::Accept);
    g.poke<uint64_t>(g.sub,0x140001000);
    CHECK(now()==F::None);   // another kind of window on top
    g.open(17);
    CHECK(cn::lists(g).empty() && !g.writes);
}
// The game's side of a row function: std::function's hidden table and object.
struct Fn { void** table; uintptr_t node; };
unsigned stockCalls,stockCopies;
void* gCopy(void* self,void* where){++stockCopies;auto* f=static_cast<Fn*>(where);*f=*static_cast<Fn*>(self);return f;}
void* gCall(void*,void* a,void* b,void*){++stockCalls;CHECK(b==reinterpret_cast<void*>(7));return a;}
void* gOther(){return nullptr;}
void* gTable[6]{reinterpret_cast<void*>(gCopy),reinterpret_cast<void*>(gCopy),reinterpret_cast<void*>(gCall),
    reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther),reinterpret_cast<void*>(gOther)};
struct Real final : Menu { // the function objects are real memory of this process
    Fn* fn;
    explicit Real(Fn* f):fn(f){block(base()+cn::rva::RowDecide,48);std::memcpy(at(base()+cn::rva::RowDecide,48),gTable,48);}
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        if(a>=reinterpret_cast<uintptr_t>(fn) && a+n<=reinterpret_cast<uintptr_t>(fn+3)){std::memcpy(out,reinterpret_cast<void*>(a),n);return true;}
        return Fake::read(a,out,n);
    }
};
void presses(){
    using F=cn::Focus;
    // The table address the game's objects start with is the image's.
    alignas(16) Fn fn[3]{};
    Real g(fn);
    const auto stock=reinterpret_cast<void**>(g.base()+cn::rva::RowDecide);
    for(int i=0;i<3;++i) fn[i]={stock,uintptr_t(0x7FF400300000+0x100*i)};
    g.rows(g.sub,{104005,104006,104001},0);
    for(int i=0;i<3;++i) g.poke<uint64_t>(g.subRows+i*cn::off::Row_Stride+cn::off::Row_Decide,reinterpret_cast<uint64_t>(fn+i));
    cn::Presses p;
    g.select(g.rail,5);
    CHECK(p.watch(g,cn::lists(g))==0 && fn[0].table==stock); // the group is closed
    g.open(2);
    CHECK(p.watch(g,cn::lists(g))==2 && p.watch(g,cn::lists(g))==2);
    CHECK(fn[0].table!=stock && fn[1].table!=stock && fn[0].table!=fn[1].table && fn[2].table==stock);
    using Copy=void*(*)(void*,void*);using Call=void*(*)(void*,void*,void*,void*);
    auto pressRow=[&](Fn& f){ // what the game does: copies the object every frame, calls the copy
        Fn copy{};
        CHECK(reinterpret_cast<Copy>(f.table[0])(&f,&copy)==&copy && copy.node==f.node);
        CHECK(reinterpret_cast<Call>(copy.table[2])(&copy,&copy,reinterpret_cast<void*>(7),nullptr)==&copy);
    };
    CHECK(p.take()==F::None);
    pressRow(fn[1]);
    CHECK(stockCalls==1 && stockCopies==1 && p.take()==F::Accept && p.take()==F::None);
    pressRow(fn[0]);pressRow(fn[0]);
    CHECK(stockCalls==3 && p.take()==F::Create && p.take()==F::Create && p.take()==F::None);
    fn[0].node+=8; // the memory now belongs to another row: the game's call still runs, no press
    pressRow(fn[0]);
    CHECK(stockCalls==4 && p.take()==F::None);
    fn[0]={reinterpret_cast<void**>(0x140001000),5}; // something else at that address stays as it is
    CHECK(p.watch(g,cn::lists(g))==1 && fn[0].table==reinterpret_cast<void**>(0x140001000));
}
void leavesOthersAlone(){
    using S=cn::NativeRow::State;
    { // a text that is already there is not ours
        Game g;g.loadMenu();g.loadTexts();
        g.poke<uint64_t>(fmgs+0x100+3*8,0x300);
        cn::NativeRow row;
        CHECK(row.tick(g,0).texts==5 && g.shown(fmgs,100003)==L"NEST");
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
    presses();
    leavesOthersAlone();
    std::puts("native COOP row: menu text, captions, selection, presses, restore and refusals ok");
}
