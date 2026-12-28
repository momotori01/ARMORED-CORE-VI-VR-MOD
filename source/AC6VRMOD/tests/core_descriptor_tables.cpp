// CPU-only tests. No device creation or mapped game resources.
#include "core_descriptor_tables.hpp"
#include "core_world_pose.hpp"
#include "core_points.hpp"
#include "garage_display.hpp"
#include <limits>

static int surfaceTest(){
    using namespace ac6;
    using namespace ac6::corepoints;
    auto l=corebounds::observed[index(8070)];
    const auto vertices=(l.next-l.vb)/corebounds::stride;
    std::vector<unsigned char> stream(l.next);
    for(unsigned i=0;i<vertices;++i){
        unsigned u=i%101;
        float xyz[]={float(int(u)-50)*.04f,6.f+.1f*(u%25),float(int(u)-50)*.05f};
        std::memcpy(stream.data()+l.vb+i*corebounds::stride,xyz,sizeof(xyz));
    }
    for(unsigned i=0;i<l.indices;++i){
        uint16_t v=uint16_t(i%vertices);
        std::memcpy(stream.data()+2*i,&v,2);
    }
    auto b=corebounds::measure(stream.data(),stream.size(),l);
    if(b.count!=vertices || sample(stream.data(),stream.size()-1,l,b) ||
       sample(stream.data(),stream.size(),{l.vb,l.next,l.indices-3},b)) return 50;
    auto capture=[&]{return sample(stream.data(),stream.size(),l,b);};
    auto c=capture();
    if(!c || c->points.size()!=101 || c->points.front().x!=-2.f ||
       c->points.front().z!=-2.5f || c->points.front().y!=6.f) return 51;
    auto prior=live.exchange(maxLive);
    if(capture() || live!=maxLive) return 52;
    live=prior;
    stream[0]=stream[1]=255;
    if(capture() || live!=prior) return 53;
    Pending p{};
    rig::Joints j{{0,6,0},{0,6.2f,0},{0,8,0},{0,8.1f,0},{-1.6f,7.7f,0},{1.6f,7.7f,0}};
    int writes=0;
    auto store=[&](const char* buf,size_t bytes){
        ++writes;
        uint32_t header[10];
        std::memcpy(header,buf,sizeof(header));
        return bytes==112+101*12 && !std::memcmp(buf,"ACP1",4) && header[1]==8070 &&
               header[2]==6 && header[3]==10 && header[4]==101 && header[5]==l.vb &&
               header[6]==l.next && header[7]==l.indices && header[8]==vertices && header[9]==101 &&
               !std::memcmp(buf+40,&j,sizeof(j)) && !std::memcmp(buf+112,c->points.data(),101*12);
    };
    auto write=[&]{return p.publish(8070,6,10,101,j,store);};
    unsigned shells=0;
    auto shell=[&](const char* buf,size_t bytes){
        ++shells;
        uint32_t h[10]{};
        std::memcpy(h,buf,sizeof(h));
        return !std::memcmp(buf,"ACS1",4) && h[1]==8070 && h[2]==6 && h[3]==10 && h[4]==101 &&
               h[5]==l.vb && h[6]==l.next && h[7]==l.indices && h[8]==vertices && h[9]==101 &&
               bytes==40+12*101 && !std::memcmp(buf+40,c->points.data(),12*101);
    };
    auto saveShell=[&]{return p.publishShell(8070,6,10,101,shell);};
    p.observe(6,100,c);
    if(p.publish(8070,5,10,101,j,store) || p.publish(8070,6,10,100,j,store) ||
       p.publish(8060,6,10,101,j,store) || p.publish(8070,6,10,101,{},store)) return 54;
    p.observe(6,101,{});
    if(write() || saveShell()) return 55;
    p.observe(6,100,c);
    p.written=maxFiles-100;
    if(write() || writes || saveShell() || shells) return 56;
    p.written=0;
    if(p.publishShell(8070,9,10,101,shell) || p.publishShell(8070,6,10,100,shell) ||
       p.publishShell(0,6,10,101,shell) || p.publishShell(8060,6,10,101,shell) ||
       p.publishShell(8070,6,0,101,shell) || shells) return 67;
    if(p.publishShell(8070,6,10,101,[](const char*,size_t){return false;}) || p.written) return 68;
    if(!saveShell() || saveShell() || shells!=1 || p.written!=40+101*12) return 69;
    p.observe(6,100,c);
    if(saveShell() || shells!=1 || !write() || write() || writes!=1 ||
       p.written!=40+101*12+112+101*12) return 57;
    c.reset();
    return live?58:0;
}
int main(){
    if(auto err=surfaceTest()) return err;
    ac6::GarageDisplay display;
    reshade::api::swapchain_desc desc{};
    desc.fullscreen_state=true;
    if(!display.requireWindow(reshade::api::device_api::d3d12,desc) || desc.fullscreen_state ||
       display.requireWindow(reshade::api::device_api::d3d12,desc)) return 22;
    int stops=0;
    auto cancel=[&]{++stops;};
    if(display.reject(false,cancel) || display.cancelled) return 23;
    for(int i=0;i<337;++i) if(!display.reject(true,cancel)) return 24;
    if(display.reject(false,cancel) || !display.cancelled || stops!=1) return 25;
    using namespace ac6::coretables;
    Cache state;
    const Index cpu{1,7},gpu{2,7},other{2,8};
    if(!valid(cpu,2) || valid({0,7},1) || valid({1,UINT32_MAX},2)) return 1;
    View view{};
    view.range.buffer.handle=42;
    view.range.offset=256;
    view.range.size=512;
    view.capacity=4096;
    state.create(cpu,view);
    if(state.find(gpu).range.buffer.handle) return 2;
    state.write(gpu,state.find(cpu));
    state.write(other,state.find(cpu));
    state.write(cpu,{});
    if(state.find(cpu).range.buffer.handle || state.find(gpu).range.offset!=256) return 3;
    state.write(gpu,state.find(cpu));
    if(state.find(gpu).range.buffer.handle || state.find(other).range.size!=512) return 4;
    state.live.erase(42);
    state.create(cpu,view);
    if(state.find(other).range.buffer.handle || !state.find(cpu).range.buffer.handle) return 5;
    state.clear();
    if(state.find(cpu).range.buffer.handle) return 6;

    using namespace ac6::coreworld;
    const Packed rigid{1,0,0,10, 0,1,0,20, 0,0,1,30};
    ObjectResult result{};
    const auto pose=decodeObjects({rigid,Packed{}},result);
    if(!pose || result!=ObjectResult::success || pose->position.x!=10 ||
       pose->position.y!=20 || pose->position.z!=30) return 7;
    if(!decodeObjects({Packed{},rigid},result) || !decodeObjects({rigid,rigid},result)) return 8;
    if(decodeObjects({},result) || result!=ObjectResult::zero) return 9;
    auto different=rigid;
    different[7]+=1;
    if(decodeObjects({rigid,different},result) || result!=ObjectResult::conflict) return 10;
    different[0]=-1;
    if(decodeObjects({different,Packed{}},result) || result!=ObjectResult::nonrigid) return 11;
    different=rigid;
    different[7]=std::numeric_limits<float>::quiet_NaN();
    if(decodeObjects({Packed{},different},result) || result!=ObjectResult::nonrigid) return 12;
    ac6::corevs::Info info;
    info.buffers.push_back({"cbObjMatrix",5,0,96,{
        {"VC_aObjMatrix",0,96,D3D_SVC_MATRIX_COLUMNS,D3D_SVT_FLOAT,4,3,2}
    }});
    if(!ac6::coreworld::select(info).field) return 13;
    info.buffers[0].reg=6;
    if(ac6::coreworld::select(info).field) return 14;
    info.buffers[0].reg=5;
    info.buffers[0].fields[0].size=48;
    if(ac6::coreworld::select(info).field) return 15;
    info.buffers[0].fields[0].size=96;
    info.buffers.push_back({"cbInstanceIdxParam",10,0,16,{
        {"VC_InstanceIdxOffset",0,4,D3D_SVC_SCALAR,D3D_SVT_INT,1,1,0}
    }});
    if(!indexBlock(info) || !ac6::coreworld::select(info).field) return 16;
    if(objectOffset(-1) || objectOffset(2) || objectOffset(INT32_MAX) ||
       objectOffset(0)!=0 || objectOffset(1)!=48) return 17;
    different=rigid;
    different[7]=21;
    Objects pair{rigid,different};
    for(int32_t i=0;i<2;++i){
        Objects chosen{};
        std::memcpy(chosen[0].data(),reinterpret_cast<const unsigned char*>(&pair)+*objectOffset(i),
                    sizeof(Packed));
        auto candidate=decodeObjects(chosen,result);
        if(!candidate || candidate->position.y!=20+i) return 18;
    }
    info.buffers[1].fields[0].type=D3D_SVT_FLOAT;
    if(indexBlock(info)) return 19;
    info.buffers[1].fields[0].type=D3D_SVT_INT;
    info.buffers[1].fields[0].offset=4;
    if(indexBlock(info)) return 20;
    info.buffers[1].fields[0].offset=0;
    info.buffers.push_back(info.buffers[1]);
    if(indexBlock(info)) return 21;
    ac6::corevs::Info scene;
    scene.vs="test_Gbuf_Skin@fixture";
    scene.buffers.push_back({"cbSceneParam",8,0,2048,{
        {"FC_MatrixProj",256,64,D3D_SVC_MATRIX_COLUMNS,D3D_SVT_FLOAT,4,4,0},
        {"FC_MatrixInvView",320,64,D3D_SVC_MATRIX_COLUMNS,D3D_SVT_FLOAT,4,4,0},
        {"VC_MatrixViewProj",384,64,D3D_SVC_MATRIX_COLUMNS,D3D_SVT_FLOAT,4,4,0}
    }});
    if(!sceneBlock(scene)) return 26;
    for(unsigned k=0;k<3;++k){
        auto bad=scene;
        auto& field=bad.buffers[0].fields[k];
        auto correct=field;
        field.name="VC_PrevMatrixViewProj"; if(sceneBlock(bad)) return 27;
        field=correct;field.offset+=4; if(sceneBlock(bad)) return 28;
        field=correct;field.size=48; if(sceneBlock(bad)) return 29;
        field=correct;field.type=D3D_SVT_INT; if(sceneBlock(bad)) return 30;
        field=correct;field.kind=D3D_SVC_MATRIX_ROWS; if(sceneBlock(bad)) return 31;
        field=correct;field.elements=1; if(sceneBlock(bad)) return 32;
        field=correct;field.cols=3; if(sceneBlock(bad)) return 33;
        field=correct;bad.buffers[0].fields.push_back(correct); if(sceneBlock(bad)) return 34;
    }
    auto bad=scene;
    bad.buffers[0].fields.pop_back(); if(sceneBlock(bad)) return 35;
    bad=scene;bad.vs="test_Velo_Skin@fixture"; if(sceneBlock(bad)) return 36;
    bad=scene;bad.truncated=true; if(sceneBlock(bad)) return 37;
    bad=scene;bad.buffers[0].size=3072; if(sceneBlock(bad)) return 38;
    bad=scene;bad.buffers.push_back(scene.buffers[0]); if(sceneBlock(bad)) return 39;

    // Camera at (3,4,5) looking down world +X. Asymmetric projection with
    // different X/Y scales catches axis, handedness and FOV confusion.
    const SceneMatrices input{
        {2,0,.1f,0, 0,3,-.2f,0, 0,0,1,-.5f, 0,0,1,0},
        {0,0,1,3, 0,1,0,4, -1,0,0,5, 0,0,0,1},
        {.1f,0,-2,9.7f, -.2f,3,0,-11.4f, 1,0,0,-3.5f, 1,0,0,-3}
    };
    auto vp=verifiedProjection(input);
    if(!vp || *vp!=input.viewProjection) return 40;
    auto uv=scenePoint(*vp,{13,5,4});
    if(!uv || std::abs(uv->x-.65f)>1.e-6f || std::abs(uv->y-.45f)>1.e-6f ||
       scenePoint(*vp,{3,4,5}) || scenePoint(*vp,{1,4,5})) return 41;
    auto alt=input;
    for(auto m:{&alt.projection,&alt.inverseView,&alt.viewProjection})
        for(int i=0;i<4;++i) for(int j=0;j<i;++j) std::swap((*m)[4*i+j],(*m)[4*j+i]);
    if(verifiedProjection(alt)!=vp) return 42;
    alt=input;alt.inverseView[7]+=.1f; if(verifiedProjection(alt)) return 43;
    alt=input;alt.viewProjection[1]=NAN; if(verifiedProjection(alt)) return 44;
    alt=input;alt.projection[5]*=1.78f; if(verifiedProjection(alt)) return 45;
    if(verifiedProjection({})) return 46;
    alt=input;
    alt.inverseView[7]+=.1f;
    auto problem=diagnoseScene(alt);
    if(problem.lensMask!=1 || problem.unverified!=vp || problem.translationError[0]<.1 ||
       problem.basisError[0]>.00001 || problem.finiteMask!=7 || problem.nonzeroMask!=7) return 47;
    alt.viewProjection[0]=NAN;
    if(diagnoseScene(alt).unverified || diagnoseScene({}).unverified) return 48;
    alt=input;
    alt.viewProjection[5]=.4f;
    alt.viewProjection[6]=.9f;
    if(diagnoseScene(alt).unverified) return 49;
    // Deliberately omit camera translation. This can only be a diagnostic.
    if(relativeOrigin(input,diagnoseScene(input))) return 60;
    alt=input;
    for(int c=0;c<4;++c) alt.viewProjection[4*c+3]=input.projection[4*c+3];
    const auto relative=alt;
    auto compare=[&](const SceneMatrices& data){
        if(verifiedProjection(data)) return false;
        auto diag=diagnoseScene(data);
        auto origin=relativeOrigin(data,diag);
        if(!origin || !diag.unverified) return false;
        auto result=scenePoint(*diag.unverified,ac6::minus(ac6::Vec{13,5,4},*origin));
        return result && std::abs(result->x-uv->x)<1.e-6f && std::abs(result->y-uv->y)<1.e-6f &&
               !scenePoint(*diag.unverified,ac6::minus(ac6::Vec{1,4,5},*origin));
    };
    if(!compare(relative)) return 61;
    for(auto m:{&alt.projection,&alt.inverseView,&alt.viewProjection})
        for(int i=0;i<4;++i) for(int j=0;j<i;++j) std::swap((*m)[4*i+j],(*m)[4*j+i]);
    if(!compare(alt)) return 62;
    alt=relative;alt.viewProjection[3]=.01f;
    if(relativeOrigin(alt,diagnoseScene(alt))) return 63;
    alt=relative;alt.inverseView[1]=.15f;
    if(relativeOrigin(alt,diagnoseScene(alt))) return 64;
    alt=relative;alt.inverseView[7]=NAN;
    if(relativeOrigin(alt,diagnoseScene(alt))) return 65;
    // A reflection can satisfy the inverse test on the linear block.
    alt=relative;alt.inverseView[2]*=-1;
    for(int c=0;c<4;++c) alt.viewProjection[4*c]*=-1;
    if(relativeOrigin(alt,diagnoseScene(alt))) return 66;
    return 0;
}
