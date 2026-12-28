// Synthetic CPU test. No runtime or game required.
#include "actor_timing.hpp"
#include <cassert>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <iostream>
using namespace ac6;
using namespace ac6::viewproof;
int main(int argc,char** argv){
    if(argc!=2)return 1;
    const auto dir=std::filesystem::path(argv[1]);
    if(!std::filesystem::create_directories(dir))return 2;
    Originals cache;
    Optical original{{},1},read=original;
    read.pose.position.x=2;
    cache.pending=original;cache.seal(7);
    assert(!cache.take(8).valid() && !cache.take(7).valid());
    cache.pending=original;cache.seal(9);
    assert(cache.take(9).valid() && !cache.take(9).valid());
    Draw draw{105,130,135};
    std::array<float,16> matrix{1,0,.125f,-1.5f, 0,2,-.25f,-5, 0,0,1,0, 0,0,1,-4};
    draw.observe(matrix,true,{});
    assert(draw.mode==1 && draw.sx==1 && draw.sy==2 && draw.ox==.125f && draw.oy==-.25f);
    auto p=draw.axes.position;
    assert(p.x==1 && p.y==3 && p.z==4);
    draw.observe(matrix,false,Vec{1,3,4});assert(!draw.mode);
    matrix[3]=matrix[7]=matrix[15]=0;
    draw.observe(matrix,false,Vec{1,3,4});assert(draw.mode==2);
    draw.observe(matrix,false,{});assert(!draw.mode);
    matrix[4]=.01f;draw.observe(matrix,true,{});assert(!draw.mode);
    matrix[4]=0;draw.observe(matrix,true,{});assert(draw.mode==1);
    actortiming::Row a{1,42,8070,"full",2,3,true,{105,120,125,105,140,150,draw},{160,4},true};
    actortiming::Row pair[]{a,a};
    accept(pair,2);assert(!take(42).frame);
    accept(&a,1);assert(!take(43).frame && !take(42).frame);
    a.paired=false;accept(&a,1);assert(!take(42).frame);
    a.paired=true;accept(&a,1);auto ok=take(42);assert(ok.frame==42 && !take(42).frame);
    viewtiming::Row row{42,42,190,210,220,1000,1,1,true};
    row.sample.frame=42;row.sample.id=7;row.sample.begin=100;row.sample.end=200;
    row.sample.write(110,true);row.sample.read(115,false);
    assert(ordered(row,ok));ok.draw.end=161;assert(!ordered(row,ok));ok.draw.end=135;
    Writer log;
    auto prior=row;prior.frame=41;prior.present=90;
    assert(log.append(dir.wstring(),prior,0,{},{},{}));
    assert(log.append(dir.wstring(),row,41,original,read,ok));
    log.gap();row.frame++;row.present+=100;
    assert(log.append(dir.wstring(),row,42,original,read,{}));
    assert(log.flush());
    std::ifstream in(dir/"seat-views.tsv",std::ios::binary);
    std::string line;
    for(int i=0;i<3;++i){
        assert(std::getline(in,line) && std::count(line.begin(),line.end(),'\t')==22);
        if(i==1)assert(line.starts_with("42\t190\t1000\t7\t41\t90\t110\t115\t1\t1\t"));
        if(i==2)assert(line.ends_with("\t0\t0\t\t"));
    }
    assert(!std::getline(in,line));
    Writer duplicate;
    assert(duplicate.append(dir.wstring(),row,42,original,read,{}));
    assert(!duplicate.flush());
    std::cout<<"PASS synthetic camera interval, scene, receipt, gap and log\n";
}
