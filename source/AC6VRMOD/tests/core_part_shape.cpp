#include "core_draw_log.hpp"
#include <cassert>
#include <sstream>
#include <iostream>
#pragma comment(lib,"d3dcompiler.lib")
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
int main(int argc,char** argv){
    using namespace partshape;
    assert(!match(81808,36,0,22698) && !match(81808,44,1,22698) && match(81808,44,0,22698));
    assert(match(1064192,44,457064,41583) && !match(1064192,44,0,41583));
    std::vector<unsigned char> data(layouts[0].size);
    for(auto l:{layouts[0],layouts[1]}){
        unsigned n=(l.limit-l.offset)/44;
        for(unsigned i=0;i<l.count;++i){
            auto k=uint16_t(i%n);
            std::memcpy(data.data()+2*(l.first+i),&k,2);
            auto v=data.data()+l.offset+44*k;
            const float x=l.first?2.f:-2.f;
            std::memcpy(v,&x,4);v[20]=l.first?13:11;v[24]=255;
        }
    }
    assert(!inspect(nullptr,data.size()) && !inspect(data.data(),data.size()-1));
    auto a=inspect(data.data(),data.size());
    assert(a && a->slice[0].all.n==42309 && a->slice[1].all.n==41583);
    assert(a->slice[0].lanes[11].hi[0]==-2 && a->slice[1].lanes[13].lo[0]==2);
    auto csv=encodeBoxes(*a,20,5,1,69,true);
    assert(heightBand(3.999f)==0 && heightBand(4)==1 && heightBand(4.125f)==2 &&
           heightBand(7.260576f)==27 && heightBand(11.999f)==64 && heightBand(12)==65);
    assert(depthMask(-2,-2)==1 && depthMask(0,0)==(uint64_t(1)<<32));
    assert(depthMask(2,3)==0 && depthMask(-3,-2.1f)==0 && depthMask(-3,3)==~uint64_t(0));
    assert(depthMask(1.9999f,2)==(uint64_t(1)<<63));
    assert(a->slice[0].bands[0].vertices.n==42309 && a->slice[0].bands[0].minAbsX==2);
    assert(a->slice[1].bands[0].vertices.n==41583 && !a->slice[1].bands[0].centerGroups);
    auto checkTSV=[](const std::string& text,unsigned expected){
        std::istringstream stream(text);std::string row;unsigned lines=0;
        while(std::getline(stream,row)){assert(std::count(row.begin(),row.end(),'\t')==20);++lines;}
        assert(lines==expected);
    };
    checkTSV(encodeBands(*a,20,5,1,69,true),133);
    assert(encodeBands(*a,20,5,1,0,true).empty());
    {
        Bands bands{};
        auto point=[&](float x,float y,float z){
            const float v[3]={x,y,z};Box q{};
            for(int k=0;k<3;++k)q.add(v);
            centerRange(bands,q);
        };
        // PID50348 F10171 eye and its nearest garage reference vertex.
        // Only these aggregate coordinates are reused. The triplets are synthetic.
        point(.169331f,7.260575f,.172750f);
        point(.154509f,7.244308f,.160656f);
        auto& e=bands[27];
        assert(e.posGroups==1 && bands[26].posGroups==1 && e.posMask==(uint64_t(1)<<34));
        assert(!e.centerGroups && !e.negGroups && !e.negMask && !e.depthMask);
        point(-.25f,7.26f,-2);point(.25f,7.26f,1.9999f);
        point(-.251f,7.26f,0);point(.251f,7.26f,0);
        assert(e.negGroups==1 && e.negMask==1 && e.posGroups==2 && e.posMask>>63);
        point(.125f,7.26f,0);point(-.125f,7.26f,-.0625f);
        assert(e.centerGroups==2 && e.depthMask==(uint64_t(3)<<31));
        assert(e.negMask==(uint64_t(1)<<31|1) && e.posMask==((uint64_t(1)<<63)|(uint64_t(5)<<32)));
        point(.2f,7.26f,2);assert(e.posGroups==4 && !e.vertices.n);
        assert(e.posMask==((uint64_t(1)<<63)|(uint64_t(5)<<32)));
    }
    // A triplet spans the eye band, but none of its corners are in it.
    {
        auto synthetic=data;
        const auto count=(layouts[0].limit-layouts[0].offset)/44;
        const uint16_t other=3;
        for(unsigned i=count;i<layouts[0].count;++i)
            if(i%count<3) std::memcpy(synthetic.data()+i*2,&other,2);
        const float p[][3]={{-.13f,7.1f,.125f},{.14f,7.5f,.1875f},{.15f,7.5f,.25f}};
        for(unsigned i=0;i<3;++i) std::memcpy(synthetic.data()+152128+44*i,p[i],12);
        auto r=inspect(synthetic.data(),synthetic.size());
        auto& band=r->slice[0].bands[27];
        assert(!band.vertices.n && band.centerGroups && band.depthMask==(uint64_t(7)<<34));
        assert(band.posGroups==1 && band.negGroups==1 && band.posMask==band.depthMask && band.negMask==band.depthMask);
        assert(r->slice[0].bands[25].vertices.n && r->slice[0].bands[25].minAbsX==.13f);
        assert(!r->slice[0].bands[30].centerGroups);
        checkTSV(encodeBands(*r,20,5,1,69,false),132);
        if(argc==3){
            std::ofstream result(argv[2],std::ios::binary);
            result<<encodeBands(*r,20,5,1,69,true);
            assert(result.good());
        }
    }
    assert(csv.find("\tcandidate\t11\t42309\t-2")!=csv.npos);
    assert(encodeBoxes(*a,20,5,1,0,true).empty());
    auto test=[&](const char* status){
        auto r=inspect(data.data(),data.size());
        auto text=encodeBoxes(*r,20,5,1,69,false);
        assert(std::string_view(r->slice[0].status)==status);
        auto bands=encodeBands(*r,20,5,1,69,false);
        if(std::string_view(status)=="position-only"){
            checkTSV(bands,132);
            assert(bands.find("\tposition-only\t0\t42309\t-2")!=bands.npos);
        }else{
            checkTSV(bands,67);
            assert(bands.find("\t-1"+std::string(14,'\t')+"\n")!=bands.npos);
        }
        assert(text.find("\t11\t42309\t")==text.npos);
        assert(text.find("\tcandidate\t13\t41583")!=text.npos);
    };
    auto v=data.data()+152128;
    for(auto k:{64,255}){
        v[20]=static_cast<unsigned char>(k);test("position-only");
        auto raw=inspect(data.data(),data.size());
        assert(raw->slice[0].all.n==42309 && raw->slice[0].lanes[11].n==0);
        auto text=encodeBoxes(*raw,20,5,1,69,false);
        assert(text.find("\tposition-only\t-1\t42309\t-2")!=text.npos);
        assert(std::count(text.begin(),text.end(),'\n')==3);
        uint16_t last;auto dst=data.data()+2*(layouts[0].count-1);
        std::memcpy(&last,dst,2);dst[0]=dst[1]=255;test("index");std::memcpy(dst,&last,2);
    }
    v[20]=11;v[24]=250;test("weights");v[24]=255;
    float x=NAN;std::memcpy(v,&x,4);test("position");
    data[0]=data[1]=255;test("index");
    List l;Batch b;corevisibility::List state;
    auto info=std::make_shared<corevs::Info>();
    info->vs="P[ACParts]_skin_Dpt_Test";info->status="dxc";
    state.targets.known=true;state.targets.stamp=10;state.targets.depth.w=state.targets.depth.h=8192;
    l.capture(10,3,81808,123456,state,info);
    assert(!l.rows[0].partial && l.rows[0].targets.known);
    info->truncated=true;l.capture(11,4,81808,0,state,info);
    assert(l.rows[1].partial && !l.rows[1].targets.known);
    b.submit(l.rows[0],10,18,93,81808);
    auto text=b.encode(21,10,false,true);
    assert(text.find("\t81808\t123456\tDpt\tunknown\t0\t1\t0\t0\t0\t8192\t8192\t")!=text.npos);
    assert(b.encode(21,11,false,false).ends_with("\t1\t0\t0\n"));
    b.submit(l.rows[1],10,18,93,81808);assert(b.lost);b.reset();
    b.submit(l.rows[0],10,18,0,81808);assert(b.lost);b.reset();
    b.submit(l.rows[0],10,18,93,152128);assert(b.lost);b.reset();
    while(!b.lost) b.submit(l.rows[0],10,18,93,81808);
    assert(b.used==64 && b.encode(21,10,false,false).ends_with("\t1\t0\t0\n"));
    unsigned n=0,hits=0;
    if(argc==2 || argc==3){
        std::ifstream stream(argv[1]);unsigned o,stride,first,count,expected;
        while(stream>>o>>stride>>first>>count>>expected){
            assert(match(o,stride,first,count)==bool(expected));++n;hits+=expected;
        }
        assert(stream.eof() && hits);
    }
    std::cout<<"PASS core_part_shape replayed="<<n<<" hits="<<hits<<"\n";
}
