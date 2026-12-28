// The stairs along edges (src/smaa.hpp), drawn on the CPU (WARP).
//   smaa_test                                        the checks
//   smaa_test --picture in.ppm out.ppm [columns] [box l t r b]   a picture of the game with it, as the headset's is drawn from
#include "smaa.hpp"
#include <dxgi1_4.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
using Microsoft::WRL::ComPtr;
using namespace ac6;
static int bad=0;
#define CHECK(x) do{ if(!(x)){ ++bad; std::printf("FAILED line %d: %s\n",__LINE__,#x); } }while(0)

struct Image {
    int w{},h{};
    std::vector<float> v;                   // rgb, stored values 0..1
    Image(int a=0,int b=0):w(a),h(b),v(size_t(a)*b*3){}
    float& at(int x,int y,int c){return v[(size_t(y)*w+x)*3+c];}
    float at(int x,int y,int c) const {return v[(size_t(std::clamp(y,0,h-1))*w+std::clamp(x,0,w-1))*3+c];}
};
struct Gpu {
    ComPtr<ID3D12Device> dev; ComPtr<ID3D12CommandQueue> queue; ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list; ComPtr<ID3D12Fence> fence; UINT64 value{}; HANDLE event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    smaa::Pass pass; int slot{};
    bool open(){
        ComPtr<IDXGIFactory4> f; ComPtr<IDXGIAdapter> a;
        D3D12_COMMAND_QUEUE_DESC q{};
        return SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&f))) && SUCCEEDED(f->EnumWarpAdapter(IID_PPV_ARGS(&a))) &&
            SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))) && SUCCEEDED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))) &&
            SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc))) &&
            SUCCEEDED(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list))) &&
            SUCCEEDED(list->Close()) && SUCCEEDED(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    }
    ComPtr<ID3D12Resource> make(D3D12_HEAP_TYPE t,D3D12_RESOURCE_DESC d,D3D12_RESOURCE_STATES s){
        D3D12_HEAP_PROPERTIES h{t}; ComPtr<ID3D12Resource> r;
        dev->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,s,nullptr,IID_PPV_ARGS(&r)); return r;
    }
    static D3D12_RESOURCE_DESC flat(UINT64 n){
        D3D12_RESOURCE_DESC d{}; d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; d.Width=n; d.Height=d.DepthOrArraySize=d.MipLevels=1; d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR; return d;
    }
    void run(){
        list->Close(); ID3D12CommandList* l[]{list.Get()}; queue->ExecuteCommandLists(1,l);
        queue->Signal(fence.Get(),++value); fence->SetEventOnCompletion(value,event); WaitForSingleObject(event,INFINITE);
    }
    // The picture through the pass, ten bits as the game's. Empty: refused.
    Image smooth(const Image& in,int columns,const float* warp=nullptr,int eye=0,float* scale=nullptr){
        D3D12_RESOURCE_DESC d{}; d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width=in.w; d.Height=in.h; d.DepthOrArraySize=d.MipLevels=1; d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R10G10B10A2_UNORM;
        const UINT pitch=(UINT(in.w)*4+255)&~255u;
        auto src=make(D3D12_HEAP_TYPE_DEFAULT,d,D3D12_RESOURCE_STATE_COPY_DEST);
        auto up=make(D3D12_HEAP_TYPE_UPLOAD,flat(UINT64(pitch)*in.h),D3D12_RESOURCE_STATE_GENERIC_READ);
        auto back=make(D3D12_HEAP_TYPE_READBACK,flat(UINT64(pitch)*in.h),D3D12_RESOURCE_STATE_COPY_DEST);
        char* p{}; up->Map(0,nullptr,(void**)&p);
        const auto q=[](float f){return uint32_t(std::clamp(f,0.f,1.f)*1023+.5f);};
        for(int y=0;y<in.h;++y) for(int x=0;x<in.w;++x) ((uint32_t*)(p+size_t(y)*pitch))[x]=q(in.at(x,y,0))|q(in.at(x,y,1))<<10|q(in.at(x,y,2))<<20|3u<<30;
        up->Unmap(0,nullptr);
        alloc->Reset(); list->Reset(alloc.Get(),nullptr);
        D3D12_TEXTURE_COPY_LOCATION a{src.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}},b{up.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};
        b.PlacedFootprint={0,{d.Format,UINT(in.w),UINT(in.h),1,pitch}};
        list->CopyTextureRegion(&a,0,0,0,&b,nullptr);
        const auto turn=[&](ID3D12Resource* r,D3D12_RESOURCE_STATES f,D3D12_RESOURCE_STATES t){
            D3D12_RESOURCE_BARRIER x{}; x.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,f,t}; list->ResourceBarrier(1,&x);
        };
        turn(src.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        const auto s=pass.record(dev.Get(),queue.Get(),list.Get(),src.Get(),slot,eye,columns,warp);
        slot=(slot+1)%3;
        if(!s.picture){run();return {};}
        if(scale) *scale=warp?s.warp[4]/warp[4]:1.f;
        turn(s.picture,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION c{s.picture,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}},e{back.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};
        e.PlacedFootprint=b.PlacedFootprint;
        list->CopyTextureRegion(&e,0,0,0,&c,nullptr);
        turn(s.picture,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        run();
        Image out(in.w,in.h);
        back->Map(0,nullptr,(void**)&p);
        for(int y=0;y<in.h;++y) for(int x=0;x<in.w;++x){ const uint32_t v=((uint32_t*)(p+size_t(y)*pitch))[x]; for(int k=0;k<3;++k) out.at(x,y,k)=float(v>>(10*k)&1023)/1023; }
        back->Unmap(0,nullptr);
        return out;
    }
};
static double toLight(double c){return c<=.04045?c/12.92:std::pow((c+.055)/1.055,2.4);}
static double toStored(double c){return c<=.0031308?c*12.92:1.055*std::pow(c,1/2.4)-.055;}

// The game's own stretching of `columns` of 80 to the full width.
static Image stretch(const Image& in,int columns){
    Image out(in.w,in.h);
    for(int y=0;y<in.h;++y) for(int x=0;x<in.w;++x){
        const double s=(x+.5)*columns/80-.5,f=s-std::floor(s); const int i=int(std::floor(s)),last=in.w/80*columns-1;
        for(int c=0;c<3;++c) out.at(x,y,c)=float((1-f)*in.at(std::clamp(i,0,last),y,c)+f*in.at(std::clamp(i+1,0,last),y,c));
    }
    return out;
}
// A half plane, dark and bright, at this angle: one sample a pixel, and what a pixel should have.
struct Plane { Image rough,right; };
static Plane plane(int side,double degrees,double shift){
    Plane p{{side,side},{side,side}};
    const double a=degrees*3.14159265358979/180,nx=std::cos(a),ny=std::sin(a),lo=toLight(.2),hi=toLight(.8);
    const auto in=[&](double x,double y){return (x-side/2.)*nx+(y-side/2.)*ny>shift;};
    for(int y=0;y<side;++y) for(int x=0;x<side;++x){
        int n=0;
        for(int j=0;j<16;++j) for(int i=0;i<16;++i) n+=in(x+(i+.5)/16,y+(j+.5)/16);
        for(int c=0;c<3;++c){p.rough.at(x,y,c)=in(x+.5,y+.5)?.8f:.2f;p.right.at(x,y,c)=float(toStored(lo+(hi-lo)*n/256));}
    }
    return p;
}
// Off the right one, in light, over the pixels on the edge.
static double off(const Image& a,const Image& right,int margin){
    double s=0; int n=0;
    for(int y=margin;y<a.h-margin;++y) for(int x=margin;x<a.w-margin;++x){
        const float r=right.at(x,y,1);
        if(std::abs(r-.2f)<.002f || std::abs(r-.8f)<.002f) continue;
        const double d=toLight(a.at(x,y,1))-toLight(r);
        s+=d*d;++n;
    }
    return n?std::sqrt(s/n):0;
}
static bool read(const char* path,Image& im){
    std::ifstream f(path,std::ios::binary); std::string m; int w=0,h=0,most=0;
    f>>m>>w>>h>>most; f.get();
    if(m!="P6" || w<=0 || h<=0 || most!=255) return false;
    im=Image(w,h); std::vector<unsigned char> b(size_t(w)*h*3); f.read((char*)b.data(),b.size());
    for(size_t i=0;i<b.size();++i) im.v[i]=b[i]/255.f;
    return bool(f);
}
static bool write(const char* path,const Image& im){
    std::ofstream f(path,std::ios::binary); f<<"P6\n"<<im.w<<" "<<im.h<<"\n255\n";
    std::vector<unsigned char> b(im.v.size()); for(size_t i=0;i<b.size();++i) b[i]=(unsigned char)(std::clamp(im.v[i],0.f,1.f)*255+.5f);
    f.write((const char*)b.data(),b.size()); return bool(f);
}

int main(int argc,char** argv){
    Gpu g;
    if(!g.open()){std::printf("no WARP device\n");return 1;}
    // ---- the compiler works beside it: nothing until it is through
    {
        CHECK(!g.smooth(Image(64,64),80).w);
        const auto from=GetTickCount64(); const bool at_once=g.pass.ready();
        while(!g.pass.ready() && GetTickCount64()-from<120000) Sleep(5);
        std::printf("compiler: %llu ms\n",GetTickCount64()-from);
        CHECK(!at_once && g.pass.ready());
        CHECK(!smaa::on && !smaa::now(5000,0));
        smaa::on=true; CHECK(smaa::now(0,0) && smaa::now(5000,3)); smaa::on=false;
    }
    if(argc>=4 && !std::strcmp(argv[1],"--picture")){
        Image in;
        if(!read(argv[2],in)) return 1;
        const auto out=g.smooth(in,argc>4?std::atoi(argv[4]):80);
        return out.w && write(argv[3],out)?0:1;
    }
    // ---- the choice
    using smaa::Choice;
    CHECK(!Choice::parse(L"0").now(0,0) && !Choice::parse(L"").now(9999,3) && Choice::parse(L"1").now(0,0) && Choice::parse(L"1").now(5000,2));
    CHECK(!Choice::parse(L"1a").now(3999,0) && Choice::parse(L"1a").now(4000,0) && !Choice::parse(L"1a").now(8000,0));
    CHECK(Choice::parse(L"s3").now(0,3) && !Choice::parse(L"s3").now(0,2) && !Choice::parse(L"s3").now(4000,0) && !Choice::parse(L"s0").wanted && !Choice::parse(L"x").wanted && !Choice::parse(L"s").wanted);
    CHECK(Choice::parse(L"s34").now(0,3) && Choice::parse(L"s34").now(0,4) && !Choice::parse(L"s34").now(0,0) && !Choice::parse(L"s34").now(0,1));
    // ---- the areas: seen from the other end, and from the other side, they are the same
    double worst=0;
    const auto apart=[&](smaa::area::Two a,smaa::area::Two b){worst=std::max({worst,std::abs(a.a-b.a),std::abs(a.b-b.b)});};
    for(int l=0;l<12;++l) for(int r=0;r<12;++r) for(int e=0;e<16;++e){
        const int mirrored=(e&1?2:0)|(e&2?1:0)|(e&4?8:0)|(e&8?4:0),turned=(e&1?4:0)|(e&4?1:0)|(e&2?8:0)|(e&8?2:0);
        const auto a=smaa::area::level(e,l,r),m=smaa::area::level(mirrored,r,l),t=smaa::area::level(turned,l,r);
        if(e!=6 && e!=7 && e!=9 && e!=11 && e!=13 && e!=14 || (l+r)%2) apart(a,m);
        if(e!=7 && e!=11 && e!=13 && e!=14) apart(a,{t.b,t.a});
    }
    std::printf("areas: mirrored and turned, off by %.4f at most\n",worst);
    CHECK(worst<1e-6);
    // ---- edges of every slope
    const int side=160;
    double before=0,after=0,least=9; int n=0;
    for(double a:{2.,5.,8.,11.,15.,20.,26.,33.,40.,45.,50.,57.,64.,71.,78.,82.,86.,88.,93.,97.,107.,118.,130.,135.,142.,155.,166.,174.,177.}) for(double s:{0.,.31}){
        const auto p=plane(side,a,s); const auto out=g.smooth(p.rough,80);
        CHECK(out.w==side); if(!out.w) return 1;
        const double b=off(p.rough,p.right,24),c=off(out,p.right,24);
        if(s==0) std::printf("  %5.1f deg: off %.4f -> %.4f  (%.1f times less)\n",a,b,c,b/c);
        before+=b;after+=c;++n;
        if(a!=45 && a!=135) least=std::min(least,b/c);
    }
    std::printf("edges: off %.4f -> %.4f on average, at least %.2f times less\n",before/n,after/n,least);
    CHECK(least>2 && before/after>2.5);
    // At exactly 45 degrees the picture is the same wherever between two rows of pixels the edge is, so one picture cannot tell what is
    // right. The best answer over all the places together is their mean, and ours has to come near it.
    for(double a:{45.,135.}){
        const auto first=plane(side,a,.04); const auto out=g.smooth(first.rough,80);
        std::vector<Plane> places; Image mean(side,side); bool same=true;
        for(int i=0;i<8;++i){
            places.push_back(plane(side,a,(i+.5)/8*std::sqrt(.5)));
            same=same && places.back().rough.v==first.rough.v;
            for(size_t k=0;k<mean.v.size();++k) mean.v[k]+=float(toLight(places.back().right.v[k])/8);
        }
        for(auto& v:mean.v) v=float(toStored(v));
        double b=0,c=0,best=0;
        for(const auto& p:places){b+=std::pow(off(p.rough,p.right,24),2);c+=std::pow(off(out,p.right,24),2);best+=std::pow(off(mean,p.right,24),2);}
        std::printf("  %5.1f deg over eight places: %.2f times less, the best there is %.2f\n",a,std::sqrt(b/c),std::sqrt(b/best));
        CHECK(same && b>c && std::sqrt(best/c)>.9);
    }
    // ---- what is mirrored in is mirrored out: the four ways to look at an edge are treated alike
    {
        const auto p=plane(side,23,.2); const auto out=g.smooth(p.rough,80);
        Image m(side,side),t(side,side);
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) for(int c=0;c<3;++c){m.at(x,y,c)=p.rough.at(side-1-x,y,c);t.at(x,y,c)=p.rough.at(y,x,c);}
        const auto mo=g.smooth(m,80),to=g.smooth(t,80);
        double a=0,b=0;
        for(int y=24;y<side-24;++y) for(int x=24;x<side-24;++x){a=std::max(a,double(std::abs(mo.at(side-1-x,y,1)-out.at(x,y,1))));b=std::max(b,double(std::abs(to.at(y,x,1)-out.at(x,y,1))));}
        std::printf("mirrored: off by %.4f, turned: %.4f\n",a,b);
        CHECK(a<.02 && b<.02);
    }
    // ---- what has no edges stays as it is, to the last bit
    {
        Image f(side,side);
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) for(int c=0;c<3;++c) f.at(x,y,c)=float((100+x*3+y*2+c*7)%1024)/1023;
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) for(int c=0;c<3;++c) f.at(x,y,c)=std::min(f.at(x,y,c),1.f);
        const auto out=g.smooth(f,80); double d=0;
        for(size_t i=0;i<f.v.size();++i) d=std::max(d,double(std::abs(out.v[i]-f.v[i])));
        std::printf("slopes of brightness: off by %.5f\n",d);
        CHECK(d<.0006);
    }
    // ---- a line thinner than a pixel that came as dots stays dots (what this cannot do)
    {
        Image w(side,side); std::fill(w.v.begin(),w.v.end(),.7f);
        for(int x=0;x<side;++x) if(x/3%2){const int y=60+x/7;for(int c=0;c<3;++c) w.at(x,y,c)=.2f;}
        const auto out=g.smooth(w,80); int gaps=0,was=0;
        for(int x=24;x<side-24;++x){const int y=60+x/7;gaps+=out.at(x,y,1)>.6f && out.at(x,y+1,1)>.6f && out.at(x,y-1,1)>.6f;was+=w.at(x,y,1)>.6f;}
        std::printf("a wire of dots: %d columns without it before, %d after\n",was,gaps);
    }
    // ---- the columns back from their stretching
    {
        std::mt19937 r(5); const int w=320,h=48;
        for(int columns:{45,52,56,61,64,68,72}){
            double noise=0;
            for(const auto& row:smaa::back::rows(columns)){double s=0;for(float f:row) s+=double(f)*f;noise=std::max(noise,std::sqrt(s));}
            Image in(w,h); const int used=w/80*columns;
            for(int y=0;y<h;++y) for(int x=0;x<used;++x) for(int c=0;c<3;++c) in.at(x,y,c)=y<h/2?float(r()%1024)/1023:float((x+y/3)/5%2)*.6f+.2f;
            const auto wide=stretch(in,columns);
            double s=0,m=0; int k=0;
            // The pass itself, seen through a weight texture with nothing in it: only edges change, so compare where there are none.
            const auto rows=smaa::back::rows(columns);
            for(int y=0;y<h;++y) for(int i=8;i<used-8;++i){
                const int base=((2*i+1)*80-columns)/(2*columns)-3; double v=0;
                for(int t=0;t<8;++t) v+=rows[i%columns][t]*std::round(wide.at(base+t,y,0)*1023)/1023;
                const double d=std::abs(v-in.at(i,y,0)); s+=d*d;m=std::max(m,d);++k;
            }
            std::printf("columns %d of 80: off %.4f, at most %.4f; noise times %.2f\n",columns,std::sqrt(s/k),m,noise);
            CHECK(std::sqrt(s/k)<.005 && m<.03 && noise<1.7);
        }
        // Through the shaders: an edge that was stretched comes out as smooth as one that was not.
        double b=0,c=0;
        for(double a:{5.,20.,45.,70.,86.,97.,120.,175.}){
            const auto p=plane(320,a,.2); Image cut(320,320);
            for(int y=0;y<320;++y) for(int x=0;x<224;++x) for(int k=0;k<3;++k) cut.at(x,y,k)=p.rough.at(x+48,y,k);
            const auto out=g.smooth(stretch(cut,56),56);
            Image got(176,320),want(176,320),was(176,320);
            for(int y=0;y<320;++y) for(int x=0;x<176;++x) for(int k=0;k<3;++k){got.at(x,y,k)=out.at(x+24,y,k);want.at(x,y,k)=p.right.at(x+72,y,k);was.at(x,y,k)=p.rough.at(x+72,y,k);}
            const double u=off(was,want,4),v=off(got,want,4);
            std::printf("  stretched, %5.1f deg: off %.4f -> %.4f\n",a,u,v);
            b+=u;c+=v;
        }
        CHECK(b/c>2.2);
        // More columns than can be taken back: smoothed as they are, all of them, and better than before.
        for(int columns:{73,79}){
            b=c=0;
            for(double a:{5.,20.,70.,86.,97.,120.,175.}){
                const auto p=plane(320,a,.2);
                const auto wide=stretch(p.rough,columns),want=stretch(p.right,columns),out=g.smooth(wide,columns);
                b+=off(wide,want,4);c+=off(out,want,4);
            }
            std::printf("  %d of 80, as they are: off %.4f -> %.4f\n",columns,b/7,c/7);
            CHECK(b/c>1.5);
        }
    }
    // ---- only what the lens shows, and the warp for the columns
    {
        const auto p=plane(320,20,0);
        const std::array<float,12> warp{.25f,.25f,1,0,.5f,0,0,0,0,.5f,0,0};
        const auto box=smaa::seen(warp.data(),320,320,3);
        CHECK(box.left==77 && box.right==243 && box.top==77 && box.bottom==243);
        float scale=0; const auto a=g.smooth(p.rough,80),b=g.smooth(p.rough,80,warp.data(),1,&scale);
        double d=0; for(int y=79;y<241;++y) for(int x=79;x<241;++x) d=std::max(d,double(std::abs(a.at(x,y,1)-b.at(x,y,1))));
        CHECK(d<.0006 && scale==1);
        g.smooth(p.rough,56,warp.data(),1,&scale);
        CHECK(std::abs(scale-.7f)<1e-6f);
        g.smooth(p.rough,73,warp.data(),1,&scale);
        CHECK(scale==1);
        const std::array<float,12> behind{0,0,-1,0,1,0,0,0,0,1,0,0};
        const auto all=smaa::seen(behind.data(),320,320,3);
        CHECK(all.left==0 && all.right==320);
    }
    // ---- another size in between, and the time
    { Image s(200,120); std::fill(s.v.begin(),s.v.end(),.4f); for(int k=0;k<9;++k) CHECK(g.smooth(s,80,nullptr,k%2).w==200); CHECK(g.smooth(plane(side,30,0).rough,80).w==side); }
    const double l=g.pass.cost(0),r=g.pass.cost(1);
    std::printf("time (on the CPU here): left %.3f right %.3f ms; none after: %.1f\n",l,r,g.pass.cost(0));
    CHECK(l>0 && r>0 && g.pass.cost(1)<0);
    CHECK(SUCCEEDED(g.dev->GetDeviceRemovedReason()));
    std::printf(bad?"%d FAILED\n":"smaa: all good\n",bad);
    return bad?1:0;
}
