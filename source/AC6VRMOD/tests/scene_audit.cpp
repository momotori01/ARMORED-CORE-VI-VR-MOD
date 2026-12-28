// No game or graphics device needed.
#include "core_world_pose.hpp"
#include "seat_view_evidence.hpp"
#include <cassert>
#include <iostream>
using namespace ac6;
using namespace ac6::coreworld;
int main(int argc,char** argv){
    corevs::Buffer decl{"cbSceneParam",8,0,2048,{}};
    for(unsigned i=0;i<3;++i){
        const char* names[]={"FC_MatrixView","FC_MatrixInvViewProj","FC_MatrixInvProj"};
        decl.fields.push_back({names[i],i?64+64*i:80u,i?64u:48u,
                               D3D_SVC_MATRIX_COLUMNS,D3D_SVT_FLOAT,4,i?4u:3u,0});
    }
    assert(scenePrefix(decl));
    auto alt=decl;alt.fields[1].offset=129;assert(!scenePrefix(alt));
    alt=decl;alt.fields[0].cols=4;assert(!scenePrefix(alt));
    alt=decl;alt.fields.push_back(alt.fields.front());assert(!scenePrefix(alt));
    alt=decl;alt.fields[1].name="other";assert(!scenePrefix(alt));
    // The same relative VP has plausible focal axes in both conventions.
    Matrix p{2,0,0,0, 0,3,0,0, 0,0,0,1, 0,0,1,0};
    Matrix ip{.5f,0,0,0, 0,1.f/3,0,0, 0,0,0,1, 0,0,1,0};
    Matrix iv{1,0,0,5, 0,1,0,7, 0,0,1,15, 0,0,0,1};
    SceneMatrices m{p,iv,p};
    sceneaudit::Prefix extra{{1,0,0,-5, 0,1,0,-7, 0,0,1,-15},ip,ip};
    struct Fake {
        unsigned model=8070;
        bool paired=false;
        uint64_t frame=49,generation=61,ticket=2;
        struct {uint64_t serial=1; int64_t qpc=20;} submit;
        struct {viewproof::Draw scene{};} reads;
        bool valid()const{return true;}
    } fake[2];
    viewproof::accept(fake,1);
    assert(!viewproof::take(49).frame && viewproof::soloScene.frame==49);
    viewproof::accept(fake,2);
    assert(!viewproof::take(49).frame && !viewproof::soloScene.frame);
    auto d=diagnoseScene(m);
    assert(!verifiedProjection(m) && d.lensMask==3 && !relativeOrigin(m,d));
    sceneaudit::Report r{};r.extended=2;
    sceneaudit::inspect(r,m,d,&extra);
    assert(r.stage==sceneaudit::sampled && r.compatible==1 && r.orientation==1 &&
           r.viewInverse==1 && r.projectionInverse==1 && r.vpInverse==1 &&
           r.pose.position.z==15 && r.focalY==3 && r.clipSign==1);
    auto rotated=m;
    for(unsigned i=0;i<4;++i)for(unsigned j=0;j<i;++j)
        std::swap(rotated.inverseView[4*i+j],rotated.inverseView[4*j+i]);
    sceneaudit::Report t{};
    sceneaudit::inspect(t,rotated,diagnoseScene(rotated),&extra);
    assert(t.orientation==2 && t.viewInverse==2 && t.pose.position.x==5);
    auto bad=extra;bad.view[3]=0;
    sceneaudit::Report q{};
    sceneaudit::inspect(q,m,d,&bad);assert(!q.viewInverse);
    bad=extra;bad.inverseProjection[5]=NAN;
    q={};sceneaudit::inspect(q,m,d,&bad);assert(!q.orientation);
    auto corrupt=m;corrupt.inverseView[1]=.14f;
    q={};sceneaudit::inspect(q,corrupt,diagnoseScene(corrupt),&extra);assert(!q.orientation);
    if(argc!=2)return 1;
    const auto dir=std::filesystem::path(argv[1]);
    if(!std::filesystem::create_directories(dir))return 2;
    viewtiming::Row row{50,50,240,250,260,1000,1,1,true};
    row.sample.frame=50;row.sample.id=1;row.sample.begin=100;row.sample.end=245;
    row.sample.write(115,false,false);row.sample.write(120,false,true);
    row.sample.write(200,true,true);row.sample.read(205,false);
    assert(row.sample.nullWrites==1 && row.sample.unmatched==2 && !row.clean());
    viewproof::Submitted scene{50,61,2,6515,190};
    scene.draw.bind=130;scene.draw.begin=140;scene.draw.end=145;scene.draw.audit=r;
    viewproof::Writer reporter;
    assert(reporter.append(dir.wstring(),row,0,{},{},scene,true));
    auto stale=scene;
    stale.frame=49;
    viewproof::saveVp(dir.wstring(),row,0,stale);
    stale=scene;stale.draw.audit.extended=1;
    viewproof::saveVp(dir.wstring(),row,0,stale);
    stale=scene;stale.draw.audit=q;
    viewproof::saveVp(dir.wstring(),row,0,stale);
    assert(reporter.flush());
    assert(std::filesystem::file_size(dir/"seat-views.tsv")==sizeof(viewproof::Writer::header)-1);
    std::ifstream raw(dir/"scene-vp.bin",std::ios::binary);
    char magic[8]{};
    uint64_t ids[14]{};
    sceneaudit::Constants sample{};
    assert(raw.read(magic,8) && !std::memcmp(magic,"AC6VP01",8));
    assert(raw.read(reinterpret_cast<char*>(ids),sizeof(ids)));
    assert(raw.read(reinterpret_cast<char*>(&sample),sizeof(sample)) && raw.peek()==EOF);
    assert(ids[0]==50 && ids[2]==1000 && ids[5]==200 && ids[13]==190);
    assert(sample.inverseView==iv && sample.projection==p && sample.viewProjection==p &&
           sample.prefix.view==extra.view && sample.prefix.inverseProjection==ip &&
           sample.prefix.inverseViewProjection==ip);
    std::ifstream in(dir/"scene-audit.tsv");
    std::string header,line;
    assert(std::getline(in,header) && std::getline(in,line));
    assert(std::count(line.begin(),line.end(),'\t')==std::count(header.begin(),header.end(),'\t'));
    assert(line.starts_with("50\t240\t0\t200\t205\t2\t1\t1\t61\t2\t6515\t"));
    std::cout<<"PASS ambiguous lens, inverse checks, axis rejection, matched timing and sidecar\n";
}
