// The two rows of this MOD in the game's pause menus (pause_rows.hpp) on a fake address space. The menu texts are made up here with
// the structure of the game's.
//   pause_rows_test            the checks
//   pause_rows_test <folder>   and the game's own four texts, xml_<name>.bin
#include "pause_rows.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"pause rows line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using namespace ac6;
namespace cn=coopnative;
namespace pr=pauserows;
// `room`: bytes of comment. Without the declaration there is always place for the rows.
std::string menu(const pr::Stock& stock,int room=200,bool debug=true){
    std::string s="<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n<MenuLauncher resource=\"X\" pauseType=\"7\">\r\n\t<!-- ";
    s.append(size_t(room),'c');
    s+=" -->\r\n";
    for(int i=0;i<stock.count();++i) s+="\t<Cmd captionID=\""+std::to_string(stock.rows[size_t(i)])+"\" url=\"menu/"+std::to_string(i)+"\"/>\r\n";
    if(debug) s+="\t<Cmd caption=\"GARAGE\" url=\"menu/g\" display=\"debugonly\"/>\r\n";
    return s+"</MenuLauncher>";
}
// The stock rows, in their order and byte for byte, and ours last.
void right(const std::string& stock,const pr::Stock& m,const std::optional<std::string>& now){
    CHECK(now && now->size()==stock.size() && pr::hasRows(*now));
    size_t at=0;
    for(int i=0;i<m.count();++i){
        const auto from=stock.find("<Cmd captionID=\""+std::to_string(m.rows[size_t(i)])+'"');
        CHECK(from!=stock.npos);
        const auto row=stock.substr(from,stock.find("/>",from)+2-from);
        const auto to=now->find(row,at);
        CHECK(to!=now->npos && now->find(row,to+1)==now->npos);
        at=to+row.size();
    }
    CHECK(now->find(pr::kXml)>=at && now->find("</MenuLauncher>")>now->find(pr::kXml));
    CHECK(now->substr(0,5)=="<?xml" || now->starts_with("<MenuLauncher "));
    CHECK(!pr::withRows(*now,m));    // never twice
}
void xml(){
    for(const auto& m:pr::kMenus){
        for(const int room:{30,200}) for(const bool debug:{false,true}) right(menu(m,room,debug),m,pr::withRows(menu(m,room,debug),m));
        CHECK(pr::withRows(menu(m,200),m)->starts_with("<?xml") && !pr::withRows(menu(m,30),m)->starts_with("<?xml"));
        CHECK(pr::withRows(menu(m)+std::string(40,'\0'),m)->ends_with(std::string(40,'\0')));
        std::string bare;                                        // no room: nothing to leave out
        for(const char c:menu(m,0,false)) if(c!='\r' && c!='\n' && c!='\t') bare+=c;
        bare.erase(bare.find("<!--"),bare.find("-->")+3-bare.find("<!--"));
        CHECK(!pr::withRows(bare,m));
        for(const auto& other:pr::kMenus) if(&other!=&m) CHECK(!pr::withRows(menu(m),other));
        const auto refuse=[&](std::string from,std::string to){
            auto s=menu(m);
            const auto i=s.find(from);
            CHECK(i!=s.npos);
            s.replace(i,from.size(),to);
            return !pr::withRows(s,m);
        };
        const auto id=[&](int i){return "captionID=\""+std::to_string(m.rows[size_t(i)])+'"';};
        CHECK(refuse(id(0),"captionID=\"999\"") && refuse(id(m.count()-1),id(0)));
        CHECK(refuse("</MenuLauncher>","<Cmd captionID=\"120099\"/></MenuLauncher>") && refuse("</MenuLauncher>","<Group/></MenuLauncher>"));
        CHECK(refuse("<?xml","<?xmk") && refuse("-->","--"));
        for(size_t n=0;n<menu(m).size();++n) CHECK(!pr::withRows(std::string_view(menu(m)).substr(0,n),m));
    }
    CHECK(!pr::withRows("",pr::kMenus[0]) && !pr::withRows(std::string(500,'\0'),pr::kMenus[0]));
}
struct Game : mem::Memory {
    static constexpr uintptr_t repo=0x7FF400010000,buckets=0x7FF400020000,node=0x7FF400030000,text=0x7FF400040000,longName=0x7FF400050000,
        msg=0x7FF400060000,groups=0x7FF400061000,array=0x7FF400062000,fmgs=0x7FF400100000,window=0x7FF400300000,rowsAt=0x7FF400310000,decides=0x7FF400320000;
    static constexpr unsigned categories=230;
    mutable std::map<uintptr_t,std::vector<uint8_t>> blocks;
    mutable unsigned writes=0;
    std::array<std::string,4> stock;
    uint8_t* at(uintptr_t a,size_t n) const {
        auto i=blocks.upper_bound(a);
        if(i==blocks.begin()) return nullptr;
        --i;
        return a+n<=i->first+i->second.size()?i->second.data()+(a-i->first):nullptr;
    }
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {const auto* p=at(a,n);if(p) std::memcpy(out,p,n);return p!=nullptr;}
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {auto* p=at(a,n);if(p){std::memcpy(p,in,n);++writes;}return p!=nullptr;}
    uintptr_t base() const noexcept override {return 0x140000000;}
    void block(uintptr_t a,size_t n){blocks[a]=std::vector<uint8_t>(n);}
    template<class T> void poke(uintptr_t a,const T& v){auto* p=at(a,sizeof(T));CHECK(p);std::memcpy(p,&v,sizeof(T));}
    template<class T> T peek(uintptr_t a) const {T v{};auto* p=at(a,sizeof(T));CHECK(p);std::memcpy(&v,p,sizeof(T));return v;}
    Game(){
        for(const auto& s:mem::kSignatures){block(base()+s.rva,16);std::memcpy(at(base()+s.rva,s.size),s.bytes.data(),s.size);}
        block(base()+cn::rva::MenuRepository,8);block(base()+cn::rva::MsgRepository,8);
        block(repo,0x200);block(buckets,8*7);block(msg,0x40);block(groups,8);block(array,8*categories);
        for(size_t k=0;k<4;++k) stock[k]=menu(pr::kMenus[k],k%2?30:200);
    }
    void loadMenus(size_t n=4){
        poke<uint64_t>(base()+cn::rva::MenuRepository,repo);
        poke<uint32_t>(repo+cn::off::Repo_Buckets,7);poke<uint64_t>(repo+cn::off::Repo_Table,buckets);
        for(size_t k=0;k<n;++k){
            const auto e=node+0x1000*k,name=longName+0x100*k,data=text+0x1000*k;
            block(e,0x90);block(name,64);block(data,stock[k].size());
            const auto title=pr::kMenus[k].name;
            poke<uint64_t>(buckets+8*k,e);
            poke<uint64_t>(e+cn::off::Res_NameSize,title.size());poke<uint64_t>(e+cn::off::Res_NameCap,title.size()<8?7:title.size());
            auto to=e+cn::off::Res_Name;
            if(title.size()>=8){poke<uint64_t>(to,name);to=name;}
            std::memcpy(at(to,title.size()*2),title.data(),title.size()*2);
            poke<uint64_t>(e+cn::off::Res_Data,data);poke<uint64_t>(e+cn::off::Res_Size,stock[k].size());
            std::memcpy(at(data,stock[k].size()),stock[k].data(),stock[k].size());
        }
    }
    std::string now(size_t k) const {return {reinterpret_cast<const char*>(at(text+0x1000*k,stock[k].size())),stock[k].size()};}
    // One group per range of ids, as in the game; the captions are the table where 100005 is "NEST".
    static constexpr uint32_t ranges[][2]{{100000,100005},{102001,102004},{104000,104010},{120001,120009}};
    static uint64_t index(uint32_t id){
        uint64_t n=0;
        for(const auto& r:ranges){
            if(id>=r[0] && id<=r[1]) return n+id-r[0];
            n+=r[1]-r[0]+1;
        }
        CHECK(false);
        return 0;
    }
    void table(unsigned category,uintptr_t f,const wchar_t* nest){
        block(f,0x400);
        poke<uint32_t>(f+cn::off::Fmg_One,1);poke<uint32_t>(f+cn::off::Fmg_Groups,uint32_t(std::size(ranges)));poke<uint64_t>(f+cn::off::Fmg_Offsets,f+0x100);
        for(size_t g=0;g<std::size(ranges);++g) poke(f+cn::off::Fmg_Group+16*g,std::array<uint32_t,4>{uint32_t(index(ranges[g][0])),ranges[g][0],ranges[g][1],0});
        poke<uint64_t>(f+0x100+8*index(100005),0x300);
        std::memcpy(at(f+0x300,24),nest,2*(std::wcslen(nest)+1));
        poke<uint64_t>(base()+cn::rva::MsgRepository,msg);
        poke<uint64_t>(msg+cn::off::Msg_Groups,groups);poke<uint32_t>(msg+cn::off::Msg_Categories,categories);
        poke<uint64_t>(groups,array);poke<uint64_t>(array+8*category,f);
    }
    void loadTexts(uintptr_t to=fmgs){table(200,to,L"NEST");table(201,to+0x1000,L"to the nest");}
    std::wstring shown(uintptr_t f,int32_t id) const {
        const auto o=peek<uint64_t>(f+0x100+8*index(uint32_t(id)));
        return o?std::wstring(reinterpret_cast<const wchar_t*>(f+o)):std::wstring{};
    }
    // The open list, as the game has built it.
    cn::List list(std::vector<int32_t> captions){
        block(window,0x1000);block(rowsAt,16*cn::off::Row_Stride);
        poke<uint64_t>(window+cn::off::Win_RowArray,rowsAt);
        for(size_t i=0;i<captions.size();++i) poke<int32_t>(rowsAt+i*cn::off::Row_Stride+cn::off::Row_Caption,captions[i]);
        return {cn::List::Kind::Other,int32_t(captions.size()),0,captions.empty()?0:captions[0],window};
    }
};
constexpr int32_t kMenu=int32_t(pr::Row::Menu),kGuide=int32_t(pr::Row::Guide);
void places(){
    using S=pr::Rows::State;
    Game g;
    pr::Rows rows;
    CHECK(rows.tick(g,1000,true,true).state==S::waiting && !g.writes);
    g.loadMenus(2);g.loadTexts();
    CHECK(rows.tick(g,1100,true,true).state==S::waiting && !g.writes);    // a few looks a second
    CHECK((rows.tick(g,1250,true,false)==pr::Rows::Status{S::waiting,0,4}));  // a pause menu stands: the texts of the menus wait
    CHECK((rows.tick(g,1500,true,true)==pr::Rows::Status{S::waiting,2,4}));
    g.loadMenus();                                                         // all of them now, and the first two loaded again
    CHECK((rows.tick(g,1750,true,true)==pr::Rows::Status{S::placed,4,4}));
    for(size_t k=0;k<4;++k) right(g.stock[k],pr::kMenus[k],g.now(k));
    CHECK(g.shown(g.fmgs,kMenu)==L"VR MENU" && g.shown(g.fmgs,kGuide)==L" " && g.shown(g.fmgs+0x1000,kGuide)==pr::text(pr::Row::Guide,true).help);
    const auto done=g.writes;
    CHECK(rows.tick(g,2800,true,true).state==S::placed && g.writes==done);
    CHECK(rows.tick(g,3900,false,true).texts==4 && g.shown(g.fmgs,kGuide)==L"VR CONTROLS" && g.writes==done+3);  // another language
    g.loadTexts(g.fmgs+0x10000);
    CHECK(rows.tick(g,5000,false,true).texts==4 && g.shown(g.fmgs+0x10000,kMenu)==L"VR MENU");
    rows.restore(g);
    for(size_t k=0;k<4;++k) CHECK(g.now(k)==g.stock[k]);
    CHECK(g.shown(g.fmgs+0x10000,kMenu).empty());

    Game other;                                                            // one menu of another version: none is changed
    other.stock[2]=menu({L"",{120020,120001,120022}});
    other.loadMenus();other.loadTexts();
    pr::Rows careful;
    CHECK(careful.tick(other,1000,true,true).state==S::refused && other.shown(other.fmgs,kMenu).empty());
    for(size_t k=0;k<4;++k) CHECK(other.now(k)==other.stock[k]);
    CHECK(careful.tick(other,9000,true,true).state==S::refused);
}
void looks(){
    for(const auto& m:pr::kMenus){
        Game g;
        std::vector<int32_t> ids(m.rows.begin(),m.rows.begin()+m.count());
        const auto see=[&](const std::vector<int32_t>& c){return pr::look(g,g.list(c));};
        CHECK(see(ids).pause && !see(ids).ours && !see(ids).right);
        auto with=ids;with.push_back(kMenu);with.push_back(kGuide);
        CHECK(see(with).pause && see(with).ours && see(with).right && see(with).rows==m.count()+2);
        // Anything else than the two behind all of the game's is wrong.
        auto wrong=with;std::swap(wrong[0],wrong[1]);CHECK(!see(wrong).right && see(wrong).ours);
        wrong=with;std::swap(wrong[wrong.size()-1],wrong[wrong.size()-2]);CHECK(!see(wrong).right);
        wrong=with;std::swap(wrong[wrong.size()-2],wrong[wrong.size()-3]);CHECK(!see(wrong).right);
        wrong=with;wrong.pop_back();CHECK(!see(wrong).right && see(wrong).ours);
        wrong=with;wrong.erase(wrong.begin());CHECK(!see(wrong).right);
        for(size_t i=0;i<ids.size();++i){                                  // the game may hide one row of AC TEST, and no other
            auto less=with;less.erase(less.begin()+ptrdiff_t(i));
            CHECK(see(less).right==(ids[i]==120010) && see(less).pause==(ids[i]==120010));
            less.resize(less.size()-2);
            CHECK(see(less).pause==(ids[i]==120010) && !see(less).ours);
        }
        wrong=with;wrong.push_back(120001);CHECK(!see(wrong).right);
        CHECK(!see({100002,101001}).pause && !see({}).pause);
        // A list that is wrong takes the rows away for good, and leaves the game's as they were.
        g.loadMenus();g.loadTexts();
        pr::Rows rows;
        CHECK(rows.tick(g,1000,true,true).state==pr::Rows::State::placed);
        wrong=with;std::swap(wrong[0],wrong[1]);
        const auto l=g.list(wrong);
        // Not for a moment, though: the game may be building the list.
        CHECK(!rows.watch(g,l,pr::look(g,l),2000) && !rows.watch(g,l,pr::look(g,l),2249) && rows.tick(g,2250,true,true).state==pr::Rows::State::placed);
        const auto none=g.list({100002,101001});
        CHECK(!rows.watch(g,none,pr::look(g,none),2250));                  // another list between: it begins anew
        const auto again=g.list(wrong);
        CHECK(!rows.watch(g,again,pr::look(g,again),2300) && !rows.watch(g,again,pr::look(g,again),2549) && rows.tick(g,3400,true,true).state==pr::Rows::State::placed);
        CHECK(!rows.watch(g,again,pr::look(g,again),2550) && rows.tick(g,5000,true,true).state==pr::Rows::State::refused);
        for(size_t k=0;k<4;++k) CHECK(g.now(k)==g.stock[k]);
    }
}
// SYSTEM (214): the text, the window, and that nothing of it touches the four pause menus.
std::string systemText(bool mark=true,std::string empty="<NullCmd/>"){
    std::string s=std::string(mark?"\xEF\xBB\xBF":"")+"<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n<MenuLauncher resource=\"S\" titleID=\"120001\">\r\n\t<!-- the children by id -->\r\n";
    int id=0;
    for(const auto c:pr::kSystemAbove) s+="\t<!-- one of them --><Cmd id=\""+std::to_string(id++)+"\" captionID=\""+std::to_string(c)+"\" />\r\n";
    s+="\t<NullCmd display=\"x?enabled=0\"/>\r\n\t<!-- gone -->"+empty+"\r\n\t<NullCmd display=\"y?enabled=0\"/>\r\n";
    for(const auto c:pr::kSystemBelow) s+="\t<Cmd captionID=\""+std::to_string(c)+"\" url=\"menu/q\"/>\r\n";
    return s+"\t<Cmd caption=\"D\" url=\"menu/d\" display=\"debugonly\"/>\r\n</MenuLauncher>\r\n";
}
void systemRight(const std::string& stock,const std::optional<std::string>& now){
    CHECK(now && now->size()==stock.size() && !pr::withSystem(*now));
    const auto own=now->find(pr::kSystemXml);
    CHECK(own!=now->npos && now->find(pr::kSystemXml,own+1)==now->npos && now->find("<NullCmd/>")==now->npos);
    CHECK(now->find("captionID=\"400020\"")<own && own<now->find("captionID=\"400080\"") && now->substr(0,8)==stock.substr(0,8));
    size_t rows=0,before=0;                                                // every other row byte for byte, in its order
    for(size_t at=stock.find("<Cmd ");at!=stock.npos;at=stock.find("<Cmd ",at+1),++rows){
        const auto row=stock.substr(at,stock.find("/>",at)+2-at);const auto to=now->find(row,before);
        CHECK(to!=now->npos);before=to+row.size();
    }
    CHECK(rows==11);
}
void systems(){
    for(const bool mark:{true,false}) systemRight(systemText(mark),pr::withSystem(systemText(mark)));
    CHECK(pr::withSystem(systemText()+std::string(30,'\0'))->ends_with(std::string(30,'\0')));
    CHECK(!pr::withSystem(systemText(true,"")) && !pr::withSystem(systemText(true,"<NullCmd/><NullCmd/>")) && !pr::withSystem("") && !pr::withSystem(menu(pr::kMenus[0])));
    for(const char* c:{"400001","400020","400090","120001","</MenuLauncher>"}){auto s=systemText();s.replace(s.find(c),6,"999999");CHECK(!pr::withSystem(s));}
    for(size_t n=0;n<systemText().size();n+=5) (void)pr::withSystem(systemText().substr(0,n));
    using S=pr::Rows::State;
    Game g;
    g.loadMenus();g.loadTexts();
    const auto stock=systemText();
    const uintptr_t e=Game::node+0x8000,data=Game::text+0x8000,name=Game::longName+0x800,list=0x7FF4000A0000,man=0x7FF4000B0000;
    const auto load=[&](const std::string& s){
        g.block(e,0x90);g.block(name,64);g.block(data,s.size());
        const uint64_t bucket=g.peek<uint64_t>(Game::buckets);
        if(bucket!=e){g.poke<uint64_t>(e+cn::off::Res_Next,bucket);g.poke<uint64_t>(Game::buckets,e);}
        g.poke<uint64_t>(e+cn::off::Res_NameSize,pr::kSystem.size());g.poke<uint64_t>(e+cn::off::Res_NameCap,pr::kSystem.size());g.poke<uint64_t>(e+cn::off::Res_Name,name);
        std::memcpy(g.at(name,pr::kSystem.size()*2),pr::kSystem.data(),pr::kSystem.size()*2);
        g.poke<uint64_t>(e+cn::off::Res_Data,data);g.poke<uint64_t>(e+cn::off::Res_Size,s.size());std::memcpy(g.at(data,s.size()),s.data(),s.size());
    };
    const auto now=[&]{return std::string(reinterpret_cast<const char*>(g.at(data,stock.size())),stock.size());};
    pr::Rows rows;
    CHECK((rows.tick(g,1000,true,true)==pr::Rows::Status{S::placed,4,4,false}));   // the text is not there yet
    load(stock);
    CHECK(!rows.tick(g,3000,true,false).system && now()==stock);                   // a menu stands: it waits
    CHECK((rows.tick(g,5000,true,true)==pr::Rows::Status{S::placed,4,4,true}));
    systemRight(stock,now());
    const auto done=g.writes;
    CHECK(rows.tick(g,7000,true,true).system && g.writes==done);
    // The window, whatever its class: read by its rows.
    if(!g.at(g.base()+cn::rva::MenuMan,8)) g.block(g.base()+cn::rva::MenuMan,8);
    g.block(man,0x600);g.block(list,16*8);g.poke<uint64_t>(g.base()+cn::rva::MenuMan,man);
    const auto see=[&](const std::vector<int32_t>& c){
        const auto l=g.list(c);
        g.poke<uint64_t>(l.window,0x123456);g.poke<int32_t>(l.window+cn::off::Win_Rows,int32_t(c.size()));
        g.poke<uint64_t>(list,0x7FF4000C0000);g.poke<uint64_t>(list+8,l.window);g.poke<uint64_t>(man+cn::off::Menu_WindowsBegin,list);g.poke<uint64_t>(man+cn::off::Menu_WindowsEnd,list+16);
        return pr::system(g);
    };
    const std::vector<int32_t> good{400001,400002,400021,400006,400010,400004,400020,0,kMenu,-1,400080,400090};
    CHECK(see(good) && see(good)->right && see(good)->row==8 && see(good)->type==0x123456);
    CHECK(see({400001,400002,400021,400006,400010,400004,kMenu,400080})->right);   // the PC without the page of the devices
    CHECK(see({400001,400002,400080})->row==-1 && !see({400001,400002,400080})->right && !rows.watch(g,see({400001,400002,400080}),1));
    CHECK(!see({100002,kMenu,400080}) && !see({120004,120002,120003,120001,kMenu,kGuide}));
    CHECK(!see({400001,400080,kMenu})->right && !see({400001,kMenu,kMenu,400080})->right && !see({400001,kMenu,400020,400080})->right && !see({400001,777,kMenu,400080})->right && !see({400001,kMenu})->right);
    const auto wrong=see({400001,400080,kMenu});
    CHECK(!rows.watch(g,wrong,9000) && !rows.watch(g,wrong,9249) && now()!=stock && !rows.watch(g,wrong,9250) && now()==stock);
    CHECK((rows.tick(g,11000,true,true)==pr::Rows::Status{S::placed,4,4,false}) && now()==stock);      // its own row is gone, the pause menus have theirs
    for(size_t k=0;k<4;++k) right(g.stock[k],pr::kMenus[k],g.now(k));
    rows.restore(g);CHECK(now()==stock);for(size_t k=0;k<4;++k) CHECK(g.now(k)==g.stock[k]);
    pr::Rows other;                                                                // and all goes back
    load(stock);CHECK(other.tick(g,15000,true,true).system && now()!=stock);
    other.restore(g);CHECK(now()==stock);
    auto strange=stock;strange.replace(strange.find("400006"),6,"400007");load(strange);
    pr::Rows careful;
    CHECK(!careful.tick(g,20000,true,true).system && std::string(reinterpret_cast<const char*>(g.at(data,strange.size())),strange.size())==strange);
}
// The game's function object of a row, in this process: a table of its own, called as the game does.
int decided=0;
void* copy(void* self,void* where){if(where) std::memcpy(where,self,16);return where;}
void* decide(void*,void*,void*,void*){++decided;return nullptr;}
struct Live final : Game {
    pr::press::Slots table{};
    std::array<std::array<uintptr_t,2>,8> object{};
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        if(a==base()+cn::rva::RowDecide){std::memcpy(out,table.data(),n);return true;}
        const auto from=reinterpret_cast<uintptr_t>(object.data());
        if(a>=from && a+n<=from+sizeof(object)){std::memcpy(out,reinterpret_cast<const void*>(a),n);return true;}
        return Game::read(a,out,n);
    }
};
void presses(){
    for(const auto& m:pr::kMenus){
        Live g;
        g.table[0]=g.table[1]=reinterpret_cast<void*>(&copy);g.table[2]=reinterpret_cast<void*>(&decide);
        std::vector<int32_t> ids(m.rows.begin(),m.rows.begin()+m.count());
        ids.push_back(kMenu);ids.push_back(kGuide);
        const auto l=g.list(ids);
        const auto stock=uint64_t(g.base()+cn::rva::RowDecide);
        for(size_t i=0;i<ids.size();++i){
            g.object[i]={stock,uintptr_t(0x1000+i)};
            g.poke<uint64_t>(g.rowsAt+i*cn::off::Row_Stride+cn::off::Row_Decide,reinterpret_cast<uintptr_t>(&g.object[i]));
        }
        pr::Rows rows;
        while(rows.take()){}                                               // presses of the menu before
        const auto n=size_t(m.count());
        CHECK(rows.watch(g,l,pr::look(g,l),1));
        for(size_t i=0;i<ids.size();++i) CHECK((g.object[i][0]==stock)==(i<n));  // the rows of the game keep the game's own function
        CHECK(!rows.take());
        const auto press=[&](size_t i){
            void* const self=&g.object[i];
            return reinterpret_cast<cn::press::Call>((*static_cast<void***>(self))[2])(self,nullptr,nullptr,nullptr);
        };
        decided=0;
        press(n+1);CHECK(rows.take()==pr::Row::Guide && !rows.take() && decided==1);
        press(n);CHECK(rows.take()==pr::Row::Menu && !rows.take() && decided==2);
        CHECK(rows.watch(g,l,pr::look(g,l),2) && !rows.take());
        // The list is built again: the copies the game has made of our rows count as well.
        uintptr_t made[2]{};
        void* const self=&g.object[n];
        CHECK(reinterpret_cast<cn::press::Clone>((*static_cast<void***>(self))[0])(self,made)==made && made[0]==g.object[n][0]);
        g.object[n][0]=0x1234;                                             // an object nobody knows: left alone
        CHECK(!rows.watch(g,l,pr::look(g,l),3) && g.object[n][0]==0x1234);
    }
}
}
// Pressed in SYSTEM: the same VR MENU, told once, and the game's own rows keep their function.
void systemPress(){
    Live g;
    g.table[0]=g.table[1]=reinterpret_cast<void*>(&copy);g.table[2]=reinterpret_cast<void*>(&decide);
    const std::vector<int32_t> ids{400001,400002,400020,kMenu,400080,400090};
    pr::System s;s.list=g.list(ids);s.row=3;s.right=true;
    const auto stock=uint64_t(g.base()+cn::rva::RowDecide);
    for(size_t i=0;i<ids.size();++i){
        g.object[i]={i==3?stock:0x777,uintptr_t(0x1000+i)};
        g.poke<uint64_t>(g.rowsAt+i*cn::off::Row_Stride+cn::off::Row_Decide,reinterpret_cast<uintptr_t>(&g.object[i]));
    }
    pr::Rows rows;
    while(rows.take()){}
    CHECK(rows.watch(g,s,1) && rows.watch(g,s,2) && !rows.take());
    for(size_t i=0;i<ids.size();++i) CHECK((g.object[i][0]==0x777)==(i!=3));
    void* const self=&g.object[3];
    decided=0;
    reinterpret_cast<cn::press::Call>((*static_cast<void***>(self))[2])(self,nullptr,nullptr,nullptr);
    CHECK(rows.take()==pr::Row::Menu && !rows.take() && decided==1);
    g.object[3][0]=0x1234;CHECK(!rows.watch(g,s,3) && g.object[3][0]==0x1234);      // an object nobody knows: left alone
    CHECK(!rows.watch(g,std::nullopt,4));
}
int main(int argc,char** argv){
    xml();places();looks();presses();systems();systemPress();
    if(argc>1){
        std::ifstream in(std::string(argv[1])+"/xml_SystemMenu.bin",std::ios::binary);
        const std::string s(std::istreambuf_iterator<char>(in),{});
        CHECK(!s.empty());
        systemRight(s,pr::withSystem(s));
        std::printf("SystemMenu: %zu bytes\n",s.size());
    }
    if(argc>1) for(const auto& m:pr::kMenus){
        std::ifstream in(std::string(argv[1])+"/xml_"+std::string(m.name.begin(),m.name.end())+".bin",std::ios::binary);
        const std::string s(std::istreambuf_iterator<char>(in),{});
        CHECK(!s.empty());
        const auto now=pr::withRows(s,m);
        right(s,m,now);
        std::printf("%ls: %zu bytes, declaration %s\n",m.name.data(),s.size(),now->starts_with("<?xml")?"kept":"left out");
    }
    std::puts("pause rows ok");
}
