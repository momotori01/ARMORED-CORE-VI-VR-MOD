// The game's picture settings in memory: only the rows asked for change, everything comes back, and the game is told.
#include "game_quality.hpp"
#include <cstdio>
#include <memory>
using namespace ac6::quality;
static int bad=0;
#define CHECK(x) do{ if(!(x)){ std::printf("line %d: %s\n",__LINE__,#x); ++bad; } }while(0)
int main(){
    // The items lie one after another, with nothing between them but the padding the game has.
    for(size_t i=0;i<kItems;++i){
        const size_t end=kItem[i].at+kItem[i].size*kRows,next=i+1<kItems?kItem[i+1].at:kSize;
        CHECK(end<=next && next-end<4);
        for(const auto& f:kItem[i].field) if(f.name) CHECK(f.at+(f.type=='b' || f.type=='c'?1:4)<=kItem[i].size);
    }
    Edit e;
    CHECK(parse("Shadow@3",e) && e.item==5 && e.row==3);
    CHECK(parse("Shadow.largest=1024",e) && e.row<0 && e.at==16 && e.bits==1024);
    CHECK(parse("Volumetric.march=-2",e) && e.at==33 && e.type=='c' && uint8_t(e.bits)==0xfe);
    CHECK(parse("Lighting.distance=0.5",e) && e.bits==0x3f000000);
    for(const char* no:{"","Shadow","Shadow@5","Shadow@","Shadow@33","Shadow.nothing=1","Shadow.largest=","Shadow.largest=1.5","Shadow.largest=x","shadow@3","Shadow.enabled=300"}) CHECK(!parse(no,e));
    CHECK(parseSets("Shadow@3|Volumetric.divide=2,Volumetric.depthDivide=2").size()==2);
    CHECK(parseSets("Shadow@3|Volumetric.divide=2,Volumetric.depthDivide=2")[1].edits.size()==2);
    CHECK(parseSets("Shadow@3|nonsense").empty() && parseSets("").empty() && parseSets("Shadow@3||SSAO@1").empty());

    CHECK(parseSets("World.distance=0.7")[0].distance==.7f && parseSets("World.shadow=0.5,Shadow@3")[0].shadow==.5f && parseSets("World.shadow=0.5,Shadow@3")[0].edits.size()==1);
    for(const char* no:{"World.distance=","World.distance=0","World.distance=9","World.distance=1x","World.nothing=1","World@1"}) CHECK(parseSets(no).empty());
    {
        std::vector<unsigned char> file(0x40+3*24+3*48+16);
        const auto put=[&](size_t at,auto v){std::memcpy(file.data()+at,&v,sizeof(v));};
        const auto get=[&](size_t at){float v;std::memcpy(&v,file.data()+at,4);return v;};
        const size_t first=0x40+3*24;
        put(0,uint32_t(first+3*48));put(10,uint16_t(3));
        for(size_t i=0;i<3;++i){put(0x40+i*24,uint64_t(i));put(0x48+i*24,int64_t(first+i*48));
            put(first+i*48,uint32_t(0x1507+i));put(first+i*48+4,1.f+i);put(first+i*48+8,.5f);put(first+i*48+12,uint32_t(0x1507));put(first+i*48+16,2.f);put(first+i*48+20,.25f);}
        const auto before=file;
        Distances d;
        CHECK(d.set(file.data(),.5f,.1f) && d.rows()==3 && get(first+4)==.5f && get(first+48+4)==1 && get(first+8)==.25f && get(first+16)==.2f && get(first+20)==.025f);
        CHECK(d.set(file.data(),2,1) && get(first+4)==2 && get(first+16)==2);       // always from the game's own, never from the last
        CHECK(d.set(file.data(),1,1) && file==before);
        Distances none;CHECK(!none.set(nullptr,.5f,1) && none.rows()==0);           // the game has not read it yet
        put(first+4,99.f);Distances wrong;CHECK(!wrong.set(file.data(),.5f,1) && !wrong.set(nullptr,.5f,1));
    }

    Tables game;
    for(size_t i=0;i<kSize;++i) game[i]=uint8_t(i*7+i/256);
    Steps asked;asked.fill(4);asked[7]=0;
    CHECK(build(game,asked,nullptr)==game);
    const auto given=parseSets("Shadow@2,Shadow.largest=1024|Effect@3|SSAO.upscale=1");
    const auto one=build(game,asked,&given[0]);
    CHECK(changed(game,one)==1u<<5);
    CHECK(std::equal(one.begin()+0xf8,one.begin()+0xf8+4*28,game.begin()+0xf8));                      // the other steps of the shadows
    CHECK(std::equal(one.begin()+0xf8+4*28,one.begin()+0xf8+4*28+16,game.begin()+0xf8+2*28));          // the row of step 2
    int32_t largest;std::memcpy(&largest,one.data()+0xf8+4*28+16,4);CHECK(largest==1024);
    const auto two=build(game,asked,&given[1]);
    CHECK(std::equal(two.begin()+0x1c0+40,two.begin()+0x1c0+80,game.begin()+0x1c0+3*40) && changed(game,two)==1u<<7);   // step 0 uses row 1
    CHECK(changed(one,two)==(1u<<5|1u<<7));

    Turns alone{1},none{0},three{3};
    CHECK(alone.now(5,false)==1 && none.now(5,true)==0);
    CHECK(three.now(1000,false)==0 && three.now(9000,false)==0 && three.now(10000,true)==0 && three.now(13999,true)==0);
    CHECK(three.now(14000,true)==1 && three.now(17999,true)==1 && three.now(18000,true)==0 && three.now(22000,true)==2 && three.now(30000,true)==3 && three.now(38000,true)==1);
    CHECK(three.now(38400,false)==1 && three.now(39000,false)==0 && three.now(50000,true)==0 && three.now(54000,true)==1);   // from the start again

    // The renderer as step() sees it.
    SetEnvironmentVariableA("AC6VR_QUALITY","Shadow@3|SSAO@1");
    const auto memory=std::make_unique<std::array<unsigned char,0x13d00>>();
    auto* r=memory->data();
    Tables live=game;
    auto* p=&live;
    std::memcpy(r+kTables,&p,8);std::memcpy(r+kAsked,&asked,sizeof(asked));std::memcpy(r+kInUse,&asked,sizeof(asked));
    const auto inUse=[&](size_t i){int32_t v;std::memcpy(&v,r+kInUse+4*i,4);return v;};
    const auto copied=[&]{std::memcpy(r+kInUse,r+kAsked,4*kItems);};      // what the game does after the comparison
    step(r,100000);CHECK(live==game && inUse(5)==4 && current==0);
    for(uint64_t t=100000;t<104000;t+=11){cockpit=t;step(r,t);CHECK(live==game);}
    cockpit=104000;step(r,104000);CHECK(current==1 && inUse(5)==kForgotten && inUse(2)==4 && live==build(game,asked,&sets()[0]));
    copied();step(r,104011);CHECK(inUse(5)==4 && turn==1);
    cockpit=108000;step(r,108000);CHECK(current==0 && live==game && inUse(5)==kForgotten);copied();
    cockpit=112000;step(r,112000);CHECK(current==2 && inUse(2)==kForgotten && inUse(5)==4);copied();
    // The player changes a step in the menu meanwhile: the set goes to the row that is used now, the old one is the game's again.
    auto other=asked;other[2]=3;std::memcpy(r+kAsked,&other,sizeof(other));
    step(r,112011);CHECK(live==build(game,other,&sets()[1]) && std::equal(live.begin()+0x32+4*7,live.begin()+0x32+5*7,game.begin()+0x32+4*7));
    step(nullptr,1);
    std::printf(bad?"%d wrong\n":"ok\n",bad);
    return bad!=0;
}
