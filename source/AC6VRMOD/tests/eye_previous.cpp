// The camera patch of the replay (kPatchHLSL in the generated ac6_replay.cpp), run on the software device over scene blocks
// laid out as AC6 lays them (cbSceneParam: the camera at +48, the one of the frame before at +448). The right eye's own
// camera of the frame before is the left eye's plus the distance between the eyes, however far the camera moved: left as it
// was, everything near seemed to have moved by that distance, and antialiasing smeared the right eye.
// And the frames without a block that CSFind knows: the camera is taken from the scene block (CSFindScene), else light and
// shadow stay the left eye's.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
static int bad;
static void check(bool ok,const char* what){if(!ok){++bad;printf("FAIL %s\n",what);}}
struct V3{float x,y,z;};
static V3 operator+(V3 a,V3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
static bool same(V3 a,V3 b,float by=2e-6f){return std::fabs(a.x-b.x)<=by && std::fabs(a.y-b.y)<=by && std::fabs(a.z-b.z)<=by;}

static std::string shader(const char* path){
    std::ifstream f(path,std::ios::binary);std::string s((std::istreambuf_iterator<char>(f)),{}),out;
    size_t at=s.find("const char kPatchHLSL[] = R\"(");
    if(at==s.npos) return out;
    at=s.find("R\"(",at);
    while(at!=s.npos){                       // neighbouring raw strings: one text
        const size_t end=s.find(")\"",at);if(end==s.npos) return {};
        out.append(s,at+3,end-at-3);
        const size_t next=s.find_first_not_of(" \t\r\n",end+2);
        if(next==s.npos || s.compare(next,3,"R\"(")) break;
        at=next;
    }
    return out;
}

constexpr UINT ringSize=1u<<16, statSize=4096*4, undoSize=32768*8, markSize=ringSize/32+4;
struct Gpu{
    ID3D11Device* dev{};ID3D11DeviceContext* ctx{};
    ID3D11ComputeShader* clear{},*find{},*own{},*fold{},*all{},*patch{},*restore{};
    ID3D11Buffer* ring{},*stat{},*undo{},*mark{},*views{},*cam{},*read{};
    ID3D11UnorderedAccessView* uav[4]{};ID3D11ShaderResourceView* srv{};
    ID3D11Buffer* raw(UINT size,UINT bind){
        D3D11_BUFFER_DESC d{size,D3D11_USAGE_DEFAULT,bind,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};ID3D11Buffer* b{};
        dev->CreateBuffer(&d,nullptr,&b);return b;
    }
    ID3D11UnorderedAccessView* write(ID3D11Buffer* b,UINT size){
        D3D11_UNORDERED_ACCESS_VIEW_DESC d{};d.Format=DXGI_FORMAT_R32_TYPELESS;d.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
        d.Buffer={0,size/4,D3D11_BUFFER_UAV_FLAG_RAW};ID3D11UnorderedAccessView* v{};dev->CreateUnorderedAccessView(b,&d,&v);return v;
    }
    ID3D11ComputeShader* make(const std::string& text,const char* entry){
        ID3DBlob* code{},*err{};ID3D11ComputeShader* s{};
        if(FAILED(D3DCompile(text.data(),text.size(),"patch",nullptr,nullptr,entry,"cs_5_0",0,0,&code,&err))){
            printf("%s: %s\n",entry,err?static_cast<const char*>(err->GetBufferPointer()):"not compiled");return nullptr;}
        dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&s);code->Release();if(err) err->Release();return s;
    }
    bool start(const std::string& text){
        if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx))) return false;
        clear=make(text,"CSClear");find=make(text,"CSFind");patch=make(text,"CSPatch");restore=make(text,"CSRestore");
        own=make(text,"CSFindScene");fold=make(text,"CSFold");all=make(text,"CSFoldAll");
        ring=raw(ringSize,D3D11_BIND_UNORDERED_ACCESS);stat=raw(statSize,D3D11_BIND_UNORDERED_ACCESS);
        undo=raw(undoSize,D3D11_BIND_UNORDERED_ACCESS);mark=raw(markSize,D3D11_BIND_UNORDERED_ACCESS);
        views=raw(4096,D3D11_BIND_SHADER_RESOURCE);
        uav[0]=write(ring,ringSize);uav[1]=write(stat,statSize);uav[2]=write(undo,undoSize);uav[3]=write(mark,markSize);
        D3D11_SHADER_RESOURCE_VIEW_DESC d{};d.Format=DXGI_FORMAT_R32_TYPELESS;d.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;
        d.BufferEx={0,1024,D3D11_BUFFEREX_SRV_FLAG_RAW};dev->CreateShaderResourceView(views,&d,&srv);
        D3D11_BUFFER_DESC c{96,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};dev->CreateBuffer(&c,nullptr,&cam);
        D3D11_BUFFER_DESC r{ringSize,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};dev->CreateBuffer(&r,nullptr,&read);
        return clear && find && own && fold && all && patch && restore && uav[0] && uav[1] && uav[2] && uav[3] && srv && cam && read;
    }
    void run(ID3D11ComputeShader* s,UINT groups){
        ctx->CSSetShader(s,nullptr,0);ctx->CSSetConstantBuffers(0,1,&cam);ctx->CSSetShaderResources(0,1,&srv);
        ctx->CSSetUnorderedAccessViews(0,4,uav,nullptr);ctx->Dispatch(groups,1,1);
    }
    UINT word(){   // the first of the counters: how the camera was found
        ctx->CopySubresourceRegion(read,0,0,0,0,stat,0,nullptr);D3D11_MAPPED_SUBRESOURCE m{};UINT v=~0u;
        if(SUCCEEDED(ctx->Map(read,0,D3D11_MAP_READ,0,&m))){memcpy(&v,m.pData,4);ctx->Unmap(read,0);}
        return v;
    }
    std::vector<float> back(){
        ctx->CopyResource(read,ring);D3D11_MAPPED_SUBRESOURCE m{};std::vector<float> out(ringSize/4);
        if(SUCCEEDED(ctx->Map(read,0,D3D11_MAP_READ,0,&m))){memcpy(out.data(),m.pData,ringSize);ctx->Unmap(read,0);}
        return out;
    }
};

struct View{UINT at,size;};
struct Ran{std::vector<float> before,patched,after;UINT found{};};
struct Axes{V3 a[3];};
static V3 at(const std::vector<float>& r,UINT o){return {r[o/4],r[o/4+1],r[o/4+2]};}
static void put(std::vector<float>& r,UINT o,V3 v,float w){r[o/4]=v.x;r[o/4+1]=v.y;r[o/4+2]=v.z;r[o/4+3]=w;}

// The camera the replay is told, looking along +z, and what it moves the right eye by.
static const V3 delta{.31f,.004f,-.02f};
static Ran run(Gpu& g,const std::vector<float>& ring,const std::vector<View>& list,V3 camera,const Axes& to={{{1,0,0},{0,1,0},{0,0,1}}},UINT off=0){
    float k[24]={to.a[0].x,to.a[0].y,to.a[0].z,0, to.a[1].x,to.a[1].y,to.a[1].z,0, to.a[2].x,to.a[2].y,to.a[2].z,0, camera.x,camera.y,camera.z,0, delta.x,delta.y,delta.z,1};
    const UINT n=static_cast<UINT>(list.size());memcpy(k+20,&n,4);memcpy(k+23,&off,4);
    const UINT zero[4]{};
    for(auto* u:g.uav) g.ctx->ClearUnorderedAccessViewUint(u,zero);
    std::vector<UINT> v(1024);for(UINT i=0;i<n;++i){v[i*2]=list[i].at;v[i*2+1]=list[i].size;}
    ID3D11ShaderResourceView* none{};g.ctx->CSSetShaderResources(0,1,&none);
    g.ctx->UpdateSubresource(g.views,0,nullptr,v.data(),0,0);g.ctx->UpdateSubresource(g.ring,0,nullptr,ring.data(),0,0);
    g.ctx->UpdateSubresource(g.cam,0,nullptr,k,0,0);
    Ran r;r.before=ring;
    g.run(g.clear,1);g.run(g.find,(n+63)/64);g.run(g.own,(n+63)/64);g.run(g.fold,n);g.run(g.all,n);g.run(g.patch,n);r.patched=g.back();r.found=g.word();
    g.run(g.restore,512);r.after=g.back();
    return r;
}
// A scene block: what the patch reads of it.
static void scene(std::vector<float>& r,UINT o,V3 now,V3 before){
    for(UINT i=0;i<512;++i) r[o/4+i]=0;
    put(r,o+48,now,1);put(r,o+448,before,1);
    // the views and projections of AC6 hold no position: the shader takes the camera away first
    put(r,o+80,{1,0,0},0);put(r,o+96,{0,1,0},0);put(r,o+112,{0,0,1},0);
    put(r,o+384,{.42f,0,0},0);put(r,o+400,{0,.74f,0},0);put(r,o+432,{0,0,1},0);
    put(r,o+464,{.42f,0,0},0);put(r,o+480,{0,.74f,0},0);put(r,o+512,{0,0,1},0);
}

// A scene block as recorded in AC TEST and in the garage on 2026-12-23: view +80, inverse view-projection +128, projection
// +256, inverse view +320. `flat`: a shadow's, without perspective.
constexpr float wide=1.278f, tall=2.272f, first=.25f;
static float dot(V3 a,V3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static float part(V3 v,int i){return i==0?v.x:i==1?v.y:v.z;}
static Axes turned(float yaw,float pitch){
    const float c=std::cos(yaw),s=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch);
    return {{{c,0,-s},{s*sp,cp,c*sp},{s*cp,-sp,c*cp}}};
}
static const V3 step{.01f,0,.02f};   // from the frame before
static void whole(std::vector<float>& r,UINT o,V3 p,const Axes& v,bool flat=false){
    for(UINT i=0;i<512;++i) r[o/4+i]=0;
    put(r,o+48,p,1);put(r,o+64,{0,0,0},1);put(r,o+176,{0,0,1/first},0);put(r,o+368,{0,0,0},1);put(r,o+448,p+step,1);
    put(r,o+256,{wide,0,0},0);put(r,o+272,{0,tall,0},0);put(r,o+288,{0,0,0},first);put(r,o+304,{0,0,flat?0.f:1.f},flat?1.f:0.f);
    for(int i=0;i<3;++i){
        put(r,o+80+16*i,v.a[i],-dot(v.a[i],p));
        put(r,o+128+16*i,{part(v.a[0],i)/wide,part(v.a[1],i)/tall,part(p,i)/first},part(v.a[2],i));
        put(r,o+320+16*i,{part(v.a[0],i),part(v.a[1],i),part(v.a[2],i)},part(p,i));
    }
}
// The block CSFind knows.
static void known(std::vector<float>& r,UINT o,V3 p,const Axes& v){
    for(UINT i=0;i<64;++i) r[o/4+i]=0;
    for(int i=0;i<3;++i) put(r,o+16*i,v.a[i],-dot(v.a[i],p));
    put(r,o+48,{0,0,0},1);put(r,o+64,{wide,0,0},0);put(r,o+80,{0,tall,0},0);put(r,o+96,{0,0,0},first);put(r,o+112,{0,0,1},0);put(r,o+240,p,0);
}
// The sun: from the world to its shadow (+64), the same from the view (+432), and in a block of its own a second cascade from the view only.
static const V3 light[3]={{.02f/3,-.01f/3,.02f/3},{.02f/3,.02f/3,-.01f/3},{-.01f/3,.02f/3,.02f/3}};
static const V3 there{.3f,-.2f,.6f};
static void sun(std::vector<float>& r,UINT o,UINT second,V3 p,const Axes& v){
    for(UINT i=0;i<192;++i) r[o/4+i]=0;
    for(UINT i=0;i<64;++i) r[second/4+i]=0;
    for(int i=0;i<3;++i){
        const V3 w=light[i],seen{dot(w,v.a[0]),dot(w,v.a[1]),dot(w,v.a[2])};
        put(r,o+64+16*i,w,part(there,i));put(r,o+432+16*i,seen,dot(w,p)+part(there,i));
        put(r,second+16*i,{4*seen.x,4*seen.y,4*seen.z},4*dot(w,p)-part(there,i));
    }
    put(r,o+112,{0,0,0},1);put(r,o+480,{0,0,0},1);put(r,second+48,{0,0,0},1);
}
static bool off(float is,float want,float room,const char* what){
    if(std::fabs(is-want)<=room) return false;
    printf("  %s: %.6f, not %.6f\n",what,is,want);return true;
}
// Where the camera itself stands, and what light and shadow are found with: all of a camera at p.
static bool stands(const std::vector<float>& r,UINT o,V3 p,const Axes& v,float room){
    int wrong=!same(at(r,o+48),p,room) || !same(at(r,o+448),p+step,room);
    for(int i=0;i<3;++i) wrong+=off(r[(o+92+16*i)/4],-dot(v.a[i],p),room,"view")+off(r[(o+332+16*i)/4],part(p,i),room,"inverse view");
    return !wrong;
}
static bool lit(const std::vector<float>& r,UINT o,UINT s,UINT second,V3 p,float room){
    int wrong=0;
    for(int i=0;i<3;++i)
        wrong+=off(r[(o+136+16*i)/4]*first,part(p,i),room,"inverse view-projection")+off(r[(s+444+16*i)/4],dot(light[i],p)+part(there,i),room,"the sun")+
               off(r[(second+12+16*i)/4],4*dot(light[i],p)-part(there,i),room,"its second cascade")+off(r[(s+76+16*i)/4],part(there,i),0,"the sun from the world");
    return !wrong;
}

int main(int argc,char** argv){
    const char* path=argc>1?argv[1]:AC6_REPLAY_SOURCE;
    const auto text=shader(path);
    if(text.empty()){printf("FAIL no shader in %s\n",path);return 1;}
    Gpu g;if(!g.start(text)){printf("FAIL the shaders or the device\n");return 1;}
    const V3 cam{.02453f,9.41475f,.34061f};          // as recorded in AC TEST, 2026-12-23
    const V3 steps[]={{0,0,0},{.00009f,-.0002f,.00009f},{-.00015f,.00009f,-.0001f},{.0002f,.0009f,.0003f},{-.025f,.01f,.097f},{1.7f,0,-3.1f}};
    const char* names[]={"the camera stands still","0.2 mm a frame, inside what counts as the same place","0.2 mm a frame, outside it","1 mm a frame","0.1 m a frame","3.5 m a frame"};
    for(int i=0;i<6;++i){
        std::vector<float> ring(ringSize/4);scene(ring,4096,cam,cam+steps[i]);
        const auto r=run(g,ring,{{4096,2048}},cam);
        check(same(at(r.patched,4096+48),cam+delta),names[i]);
        const V3 got=at(r.patched,4096+448),want=cam+steps[i]+delta;
        if(!same(got,want)) printf("  %s: the frame before is off by %.3f mm\n",names[i],1000*std::sqrt(std::pow(got.x-want.x,2)+std::pow(got.y-want.y,2)+std::pow(got.z-want.z,2)));
        check(same(got,want),names[i]);
        check(!memcmp(r.after.data(),r.before.data(),ringSize),"everything is put back");
    }
    // 176. The fourth number beside the place of before: the game works it out, and it is not always 1 to the last bit. The first two places are frame 1387 of the run of 2026-12-26 in AC TEST (a step to the side).
    {
        const V3 stood{.5711846f,8.830871f,.11329082f},was{.5711339f,8.822266f,.10996513f};
        struct Fourth{V3 now,before;UINT bits;bool place;};
        const Fourth seen[]={{stood,was,0x3f800001u,true},{cam,cam+steps[4],0x3f800001u,true},{cam,cam+steps[4],0x3f7fffffu,true},{cam,cam+steps[4],0x3f7ffffeu,true},{cam,cam+steps[4],0x3f7ffffcu,true},
            {cam,cam+steps[4],0x3f8020c5u,false},{cam,cam+steps[4],0x3f7fbe77u,false},{cam,cam+steps[4],0x3f000000u,false},{cam,cam+steps[4],0u,false}};     // 1.001, .999, .5, 0
        for(const Fourth& f:seen){
            std::vector<float> ring(ringSize/4);scene(ring,4096,f.now,f.before);memcpy(&ring[(4096+460)/4],&f.bits,4);
            const auto r=run(g,ring,{{4096,2048}},f.now);
            check(same(at(r.patched,4096+48),f.now+delta),"the camera itself, whatever stands beside the one of before");
            check(same(at(r.patched,4096+448),f.place?f.before+delta:f.before),f.place?"a 1 that is a few units of the last bit off is a place all the same":"what is no place is left alone");
            check(!memcmp(&r.patched[(4096+460)/4],&f.bits,4) && !memcmp(r.after.data(),r.before.data(),ringSize),"the fourth number stays, and everything is put back");
        }
    }
    {   // the same bytes through several views, and many blocks at once: each moved once
        std::vector<float> ring(ringSize/4);std::vector<View> list;
        for(UINT b=0;b<12;++b){scene(ring,4096+b*2048,cam,cam+steps[b%6]);for(int n=0;n<5;++n) list.push_back({4096+b*2048,2048});}
        const auto r=run(g,ring,list,cam);
        for(UINT b=0;b<12;++b) check(same(at(r.patched,4096+b*2048+448),cam+steps[b%6]+delta) && same(at(r.patched,4096+b*2048+48),cam+delta),"several views of one block");
        check(!memcmp(r.after.data(),r.before.data(),ringSize),"several views: put back");
    }
    {   // blocks that are not this camera's, or have no frame before
        std::vector<float> ring(ringSize/4);const V3 sun{40.f,120.f,-7.f},moved=cam+steps[2];
        scene(ring,4096,sun,moved);
        scene(ring,8192,cam,{3.4e38f,3.4e38f,3.4e38f});
        scene(ring,12288,cam,moved);ring[(12288+460)/4]=0;        // not a position
        scene(ring,16384,cam,moved);                              // seen through a view of another size
        scene(ring,20480,cam,{NAN,0,INFINITY});
        const auto r=run(g,ring,{{4096,2048},{8192,2048},{12288,2048},{16384,1024},{20480,2048}},cam);
        for(UINT o:{4096u,8192u,12288u,16384u,20480u})
            check(!memcmp(&r.patched[(o+448)/4],&ring[(o+448)/4],16),"another block's value is left alone");
        check(!memcmp(r.after.data(),r.before.data(),ringSize),"other blocks: put back");
    }
    // no block that CSFind knows
    for(const V3 p:{cam,V3{3900.3f,120.7f,-2811.9f}}){
        const float room=p.x>100?2e-3f:2e-5f;
        const Axes v=turned(.17f,-.06f);
        const std::vector<View> list{{4096,2048},{8192,768},{12288,256}};
        std::vector<float> ring(ringSize/4);whole(ring,4096,p,v);sun(ring,8192,12288,p,v);
        const struct {V3 at;Axes to;const char* what;} told[]={{p,v,"the camera as told"},{p+V3{.4f,-.1f,.3f},turned(0,0),"the picture's camera is another than the one told"}};
        for(const auto& t:told){
            const auto r=run(g,ring,list,t.at,t.to);
            check(r.found==2,t.what);
            check(stands(r.patched,4096,p+delta,v,room) && lit(r.patched,4096,8192,12288,p+delta,room),t.what);
            check(!memcmp(r.after.data(),r.before.data(),ringSize),"put back");
        }
        {   // as before: the camera moves, light and shadow stay the left eye's; and nothing at all moves where the camera told is another
            const auto r=run(g,ring,list,p,v,512);
            check(!r.found && stands(r.patched,4096,p+delta,v,room) && lit(r.patched,4096,8192,12288,p,room),"AC6VR_EYE_SCENE=0");
            const auto o=run(g,ring,list,told[1].at,told[1].to,512);
            check(!o.found && !memcmp(o.patched.data(),o.before.data(),ringSize),"AC6VR_EYE_SCENE=0, another camera");
        }
        {   // with a block that CSFind knows: that one, and the same comes out
            auto both=ring;known(both,16384,p,v);auto with=list;with.push_back({16384,256});
            const auto r=run(g,both,with,told[1].at,told[1].to);
            check(r.found==1 && stands(r.patched,4096,p+delta,v,room) && lit(r.patched,4096,8192,12288,p+delta,room),"CSFind's block comes first");
        }
        {   // a shadow's view, one that is far away, one that looks back, one whose place is not its view's, a piece of the ring, and a square picture
            std::vector<float> none(ringSize/4);
            whole(none,4096,p,v,true);whole(none,8192,p+V3{0,0,3.5f},v);whole(none,12288,p,turned(2.5f,0));
            whole(none,16384,p,v);none[(16384+92)/4]+=.05f;whole(none,20480,p,v);
            whole(none,24576,p,v);none[(24576+276)/4]=wide;
            const auto r=run(g,none,{{4096,2048},{8192,2048},{12288,2048},{16384,2048},{20480,2048u|0x80000000u},{24576,2048}},p+V3{.4f,-.1f,.3f});
            check(!r.found,"none of these is the camera");
        }
    }
    printf("%d failed\n",bad);
    return bad!=0;
}
