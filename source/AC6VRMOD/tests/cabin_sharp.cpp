// The cabin's pictures at their full size and the labels drawn anew (cabin_sharp.hpp, worn_print.hpp): the file is only taken when it
// is the right one, the shader texts are translated, the words are letters that exist and stand on their plates, the places on the
// picture belong to the walls and the console they are meant for, and what is drawn (worn_draw.hpp) stands where no surface looks. When
// cockpit-fine.ac6surf lies beside the mesh, it has to hold what is drawn here: new words need a new file (prepare_cockpit_fine.py).
// cabin_sharp_test [cockpit.ac6mesh]
// cabin_sharp_test --draw FILE      writes what prepare_cockpit_fine.py puts on the picture
#include "cabin_sharp.hpp"
#include "worn_print.hpp"
#include "worn_draw.hpp"
#include "startup_panel.hpp"
#include "purge_label.hpp"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"cabin_sharp line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace ac6;
namespace {
std::vector<float> table(const std::string& text,const std::string& name){ // the numbers of a table of the shader
    size_t at=text.find(name);
    CHECK(at!=text.npos);
    at=text.find('{',at);
    const size_t end=text.find('}',at); // two tables may share a line
    CHECK(end!=text.npos);
    std::vector<float> out;
    for(size_t i=at;i<end;){
        if(text.compare(i,2,"//")==0){i=text.find('\n',i);continue;}
        if(text.compare(i,9,"(float4)0")==0){out.insert(out.end(),4,0.f);i+=9;continue;}
        if(text.compare(i,5,"float")==0){i=text.find('(',i);continue;}
        if(std::isdigit(static_cast<unsigned char>(text[i])) || text[i]=='-' || text[i]=='.'){
            char* next=nullptr;
            out.push_back(std::strtof(text.data()+i,&next));
            i=size_t(next-text.data());
            continue;
        }
        ++i;
    }
    return out;
}
void translated(const std::string& text,const char* entry){
    Microsoft::WRL::ComPtr<ID3DBlob> code,error;
    const auto r=D3DCompile(text.data(),text.size(),"cabin_sharp",nullptr,nullptr,entry,"ps_5_0",0,0,&code,&error);
    if(FAILED(r) && error) std::fputs(static_cast<const char*>(error->GetBufferPointer()),stderr);
    CHECK(SUCCEEDED(r));
}
const std::string head=std::string("Texture2D paint:register(t0);SamplerState surface:register(s0);\n")+startupPanelShader+purgeLabelShader+
                       cabinSharpShader+wornPrintShader;
constexpr int labels=11,side4=4096;
struct Spot{int x,y,w,h;}; // on the 4096 picture: a label, or behind them the grain, with the ground around it
std::vector<Spot> spots(){
    const std::string text=wornPrintShader;
    const auto size=table(text,"wornSize["),place=table(text,"wornPlace[");
    CHECK(size.size()==4*labels && place.size()==3*labels);
    std::vector<Spot> out;
    for(int k=0;k<labels;++k){
        const float fine=place[3*k+2];
        const int w=4*int(std::ceil((2*size[4*k+2]*fine+16)/4)),h=4*int(std::ceil((2*size[4*k+3]*fine+16)/4));
        out.push_back({int(place[3*k])-w/2,int(place[3*k+1])-h/2,w,h});
    }
    const char* at=std::strstr(cabinSharpShader,"grainPlace=float2(");
    int x=0,y=0;
    CHECK(at && std::sscanf(at,"grainPlace=float2(%d,%d)",&x,&y)==2);
    out.push_back({x-16,y-16,160,160});
    return out;
}
// A picture of one place, drawn by the processor's own Direct3D (WARP): what worn_draw.hpp draws there, or what the file has.
class Draw{
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11Device> device;Ptr<ID3D11DeviceContext> context;Ptr<ID3D11VertexShader> whole;Ptr<ID3D11PixelShader> label,grain,file;Ptr<ID3D11Buffer> which;
    Ptr<ID3DBlob> code(const std::string& text,const char* entry,const char* kind){
        Ptr<ID3DBlob> out,error;
        const auto r=D3DCompile(text.data(),text.size(),"worn_draw",nullptr,nullptr,entry,kind,0,0,&out,&error);
        if(FAILED(r) && error) std::fputs(static_cast<const char*>(error->GetBufferPointer()),stderr);
        CHECK(SUCCEEDED(r));
        return out;
    }
public:
    Draw(){
        CHECK(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context)));
        const std::string text=head+wornDrawShader+R"(
cbuffer Which:register(b0){float2 corner;uint which;};
Texture2D have:register(t1);
float4 vs(uint i:SV_VertexID):SV_Position{return float4(i==1?3:-1,i==2?-3:1,0,1);}
float4 label(float4 at:SV_Position):SV_Target{return wornDraw(which,at.xy+corner);}
float4 grain(float4 at:SV_Position):SV_Target{return grainDraw(at.xy+corner);}
float4 file(float4 at:SV_Position):SV_Target{return have.Load(int3(at.xy,0));}
)";
        const auto pixel=[&](const char* entry,Ptr<ID3D11PixelShader>& out){
            const auto c=code(text,entry,"ps_5_0");CHECK(SUCCEEDED(device->CreatePixelShader(c->GetBufferPointer(),c->GetBufferSize(),nullptr,&out)));
        };
        const auto v=code(text,"vs","vs_5_0");
        CHECK(SUCCEEDED(device->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&whole)));
        pixel("label",label);pixel("grain",grain);pixel("file",file);
        D3D11_BUFFER_DESC b{16,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
        CHECK(SUCCEEDED(device->CreateBuffer(&b,nullptr,&which)));
    }
    // rgb as it stands in a file, a as it is. `blocks`: the BC7 blocks of the place.
    std::vector<std::uint8_t> operator()(const Spot& s,int k,const std::vector<std::uint8_t>* blocks=nullptr){
        D3D11_TEXTURE2D_DESC d{UINT(s.w),UINT(s.h),1,1,DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
        Ptr<ID3D11Texture2D> target,read,given;Ptr<ID3D11RenderTargetView> view;Ptr<ID3D11ShaderResourceView> seen;
        CHECK(SUCCEEDED(device->CreateTexture2D(&d,nullptr,&target)) && SUCCEEDED(device->CreateRenderTargetView(target.Get(),nullptr,&view)));
        d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        CHECK(SUCCEEDED(device->CreateTexture2D(&d,nullptr,&read)));
        if(blocks){
            CHECK(blocks->size()==size_t(s.w)*s.h);
            D3D11_TEXTURE2D_DESC g{UINT(s.w),UINT(s.h),1,1,DXGI_FORMAT_BC7_UNORM_SRGB,{1,0},D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE,0,0};
            const D3D11_SUBRESOURCE_DATA data{blocks->data(),UINT(4*s.w),0};
            CHECK(SUCCEEDED(device->CreateTexture2D(&g,&data,&given)) && SUCCEEDED(device->CreateShaderResourceView(given.Get(),nullptr,&seen)));
        }
        const struct{float x,y;std::uint32_t k,none;} now{float(s.x),float(s.y),std::uint32_t(k),0};
        context->UpdateSubresource(which.Get(),0,nullptr,&now,0,0);
        const D3D11_VIEWPORT port{0,0,float(s.w),float(s.h),0,1};
        context->RSSetViewports(1,&port);
        context->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(whole.Get(),nullptr,0);
        context->PSSetShader(blocks?file.Get():k<labels?label.Get():grain.Get(),nullptr,0);
        context->PSSetConstantBuffers(0,1,which.GetAddressOf());
        context->PSSetShaderResources(1,1,seen.GetAddressOf());
        context->Draw(3,0);
        context->CopyResource(read.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE m{};
        CHECK(SUCCEEDED(context->Map(read.Get(),0,D3D11_MAP_READ,0,&m)));
        std::vector<std::uint8_t> out(size_t(4)*s.w*s.h);
        for(int y=0;y<s.h;++y) std::memcpy(&out[size_t(4)*s.w*y],static_cast<const char*>(m.pData)+size_t(m.RowPitch)*y,size_t(4)*s.w);
        context->Unmap(read.Get(),0);
        return out;
    }
};
// Do a triangle and a rectangle touch?
bool touch(const float (&t)[3][2],const Spot& s){
    const float l=float(s.x),r=float(s.x+s.w),u=float(s.y),d=float(s.y+s.h);
    if(std::max({t[0][0],t[1][0],t[2][0]})<=l || std::min({t[0][0],t[1][0],t[2][0]})>=r || std::max({t[0][1],t[1][1],t[2][1]})<=u || std::min({t[0][1],t[1][1],t[2][1]})>=d) return false;
    for(int i=0;i<3;++i){ // an edge with the whole rectangle on its far side
        const float *a=t[i],*b=t[(i+1)%3],*c=t[(i+2)%3],nx=a[1]-b[1],ny=b[0]-a[0],own=nx*(c[0]-a[0])+ny*(c[1]-a[1]),sign=own<0?-1.f:1.f;
        float most=-1e30f;
        for(float x:{l,r}) for(float y:{u,d}) most=std::max(most,sign*(nx*(x-a[0])+ny*(y-a[1])));
        if(most<=0) return false;
    }
    return true;
}
}
int main(int n,char** args){
    if(n==3 && !std::strcmp(args[1],"--draw")){
        std::ofstream out(std::filesystem::path(args[2]),std::ios::binary);
        const auto all=spots();
        const std::uint32_t count=std::uint32_t(all.size());
        out.write("AC6WORN1",8);out.write(reinterpret_cast<const char*>(&count),4);
        Draw draw;
        for(size_t k=0;k<all.size();++k){
            const auto p=draw(all[k],int(k));
            out.write(reinterpret_cast<const char*>(&all[k]),16);out.write(reinterpret_cast<const char*>(p.data()),std::streamsize(p.size()));
        }
        CHECK(out.flush().good());
        std::printf("cabin_sharp: %u places drawn\n",count);
        return 0;
    }
    // The file.
    const auto folder=std::filesystem::temp_directory_path()/("ac6vr-sharp-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(folder);
    const auto opens=[&]{std::ifstream in;return CabinSharp::open(folder,in);};
    const auto put=[&](const char* text){std::ofstream(folder/CabinSharp::file,std::ios::binary)<<text;};
    SetEnvironmentVariableW(L"AC6VR_CABIN_SHARP",nullptr);
    CHECK(!opens());
    put("AC6SRF01 and more");CHECK(!opens());
    put("AC6SRF");CHECK(!opens());
    put("AC6SRF02 and more");CHECK(opens());
    {std::ifstream in;CHECK(CabinSharp::open(folder,in) && in.tellg()==std::streampos(8));} // the pictures come next
    SetEnvironmentVariableW(L"AC6VR_CABIN_SHARP",L"0");CHECK(!opens());
    SetEnvironmentVariableW(L"AC6VR_CABIN_SHARP",L"1");CHECK(opens());
    SetEnvironmentVariableW(L"AC6VR_CABIN_SHARP",nullptr);
    std::filesystem::remove(folder/CabinSharp::file);
    std::filesystem::remove(folder);

    // The shader texts.
    translated(head+"float4 ps(float4 c:SV_Position,float2 uv:TEXCOORD,nointerpolation uint part:PART):SV_Target{return float4(sharpPaint(uv,part),1);}","ps");
    translated(head+"float4 ps(float4 c:SV_Position,float3 p:POSITION,float3 m:NORMAL):SV_Target{return cabinGrain(p,normalize(m));}","ps");
    translated(head+"float4 ps(float4 c:SV_Position,float2 uv:TEXCOORD,float3 p:POSITION):SV_Target{return float4(sharpPaint(uv,0),1)+wornPrint(uv,p.x<0);}","ps");

    // The tables of the labels.
    constexpr int plain=7; // the first ones are made of the tables, the last four have a function each
    const std::string text=std::string(wornPrintShader)+wornDrawShader;
    const auto at=table(text,"wornAt["),size=table(text,"wornSize["),hand=table(text,"wornHand["),round=table(text,"wornRound["),
               field=table(text,"wornField["),fieldEnd=table(text,"wornFieldEnd["),fieldInk=table(text,"wornFieldInk["),
               print=table(text,"wornScrawls["),printEnd=table(text,"wornScrawlEnd["),printInk=table(text,"wornScrawlInk["),
               letters=table(text,"wornText["),wordAt=table(text,"wornWordAt["),wordLong=table(text,"wornWordLong["),word=table(text,"wornWord["),
               ink=table(text,"wornInk[");
    CHECK(at.size()==4*labels && size.size()==4*labels && hand.size()==labels && round.size()==labels && word.size()==4*plain && wordLong.size()==plain);
    CHECK(fieldEnd.size()==plain+1 && printEnd.size()==plain+1 && wordAt.size()==plain+1);
    CHECK(field.size()==4*fieldInk.size() && fieldEnd.back()==float(fieldInk.size()));
    CHECK(print.size()==4*printInk.size() && printEnd.back()==float(printInk.size()) && ink.size()==24);
    for(float i:fieldInk) CHECK(i>=0 && i<8);
    for(float i:printInk) CHECK(i>=0 && i<8);
    for(float c:ink) CHECK(c>0 && c<.6f); // paint, no light
    for(int k=0;k<labels;++k){
        const float *s=&size[4*k],*a=&at[4*k];
        CHECK(std::abs(a[2]*a[2]+a[3]*a[3]-1)<1e-3f && std::abs(hand[k])==1 && round[k]>=0 && round[k]<=s[3]);
        for(int j=0;j<k;++j) CHECK(std::hypot(at[4*j]-a[0],at[4*j+1]-a[1])>8);
        if(k>=plain) continue;
        const auto within=[&](float l,float t,float r,float b){return l>=s[0]-s[2]-.05f && r<=s[0]+s[2]+.05f && t>=s[1]-s[3]-.05f && b<=s[1]+s[3]+.05f;};
        CHECK(fieldEnd[k]<fieldEnd[k+1] && printEnd[k]<=printEnd[k+1]);
        for(int i=int(fieldEnd[k]);i<int(fieldEnd[k+1]);++i){
            const float* f=&field[4*i];
            CHECK(f[0]<=f[2] && f[1]<=f[3] && within(f[0],f[1],f[2],f[3]));
        }
        for(int i=int(printEnd[k]);i<int(printEnd[k+1]);++i){
            const float* f=&print[4*i];
            CHECK(f[0]<=f[2] && f[3]<2 && within(f[0],f[1]-.5f*f[3],f[2],f[1]+.5f*f[3]));
        }
        CHECK(wordAt[k]+wordLong[k]<=float(letters.size()) && (k<3?wordLong[k]==(k?0:7):wordLong[k]>=7));
        if(wordLong[k]>0){const float* w=&word[4*k];CHECK(w[0]<w[2] && within(w[0],w[1]-.5f*w[3],w[2],w[1]+.5f*w[3]));}
    }
    // Every label, with what gives way around it, lies in the squares of the picture that are looked at, and few others are.
    const auto rows=table(text,"wornRows[");
    CHECK(rows.size()==32);
    int squares=0;
    for(float r:rows) for(int i=0;i<32;++i) squares+=std::uint32_t(r)>>i&1;
    CHECK(squares<=2*labels);
    for(int k=0;k<labels;++k) for(int i=-40;i<=40;++i) for(int j=-40;j<=40;++j){
        const float *a=&at[4*k],*s=&size[4*k],px=s[0]+i/40.f*(s[2]+2),py=s[1]+j/40.f*(s[3]+2);
        const float x=a[0]+px*a[2]-py*a[3]*hand[k],y=a[1]+px*a[3]+py*a[2]*hand[k];
        CHECK(x>0 && y>0 && x<2048 && y<2048 && (std::uint32_t(rows[size_t(y)/64])>>(int(x)/64)&1));
    }
    // Where they stand drawn: whole blocks of the picture, clear of each other.
    const auto drawn=spots();
    for(size_t i=0;i<drawn.size();++i){
        const auto& a=drawn[i];
        CHECK(a.x>=0 && a.y>=0 && a.x+a.w<=side4 && a.y+a.h<=side4 && a.x%4==0 && a.y%4==0 && a.w%4==0 && a.h%4==0);
        for(size_t j=0;j<i;++j){const auto& b=drawn[j];CHECK(a.x+a.w<=b.x || b.x+b.w<=a.x || a.y+a.h<=b.y || b.y+b.h<=a.y);}
    }
    // What the words say.
    const char* names="STANDBYREOLICFPGHMUWKVX"; // purgeGlyphDistance
    std::string said;
    const auto say=[&](int first,int count){
        CHECK(first>=0 && first+count<=int(letters.size()));
        for(int i=first;i<first+count;++i){
            const int id=int(letters[size_t(i)]);
            CHECK(id==99 || id>=0 && id<23);
            said+=id==99?' ':names[id];
        }
        said+='/';
    };
    for(int k=0;k<plain;++k) say(int(wordAt[k]),int(wordLong[k]));
    CHECK(said=="CAUTION///AUX POWER/EN RESERVE/BATTERY/COOL PUMP/");
    said.clear();
    std::vector<std::array<float,4>> plate;
    for(int i=int(fieldEnd[1])+2;i<int(fieldEnd[2]);++i) plate.push_back({field[4*i],field[4*i+1],field[4*i+2],field[4*i+3]});
    for(size_t i=text.find("wornLine(p,float4(");i!=text.npos;i=text.find("wornLine(p,float4(",i+1)){ // those of the last four, and of the name plate
        int first=-1,count=0;
        if(i>text.find("float wornPlate(")){ // on the plate, clear of its frame, of the white fields and of the other words
            float w[4];
            CHECK(std::sscanf(text.c_str()+i,"wornLine(p,float4(%f,%f,%f,%f)",w,w+1,w+2,w+3)==4);
            const std::array<float,4> box{w[0],w[1]-.5f*w[3],w[2],w[1]+.5f*w[3]};
            const float* inner=&field[4*(size_t(fieldEnd[1])+1)];
            CHECK(box[0]>=inner[0]+.3f && box[1]>=inner[1]+.3f && box[2]<=inner[2]-.3f && box[3]<=inner[3]-.3f);
            for(const auto& o:plate) CHECK(box[2]+.3f<=o[0] || o[2]+.3f<=box[0] || box[3]+.3f<=o[1] || o[3]+.3f<=box[1]);
            plate.push_back(box);
        }
        CHECK(std::sscanf(text.c_str()+text.find("),",i),"),%du,%du,aa)",&first,&count)==2);
        say(first,count);
    }
    CHECK(said=="CAUTION/CLOSED SYSTEM/REMOVE CAP/SLOWLY/IMPORTANT/CAUTION/"
                "ARMORED CORE/COCKPIT UNIT/MODEL/SERIAL/EN OUTPUT/MASS/LOAD LIMIT/CORE/INSPECTED/");

    // Where the places of the picture are in the cabin.
    if(n>1){
        std::ifstream in(std::filesystem::path(args[1]),std::ios::binary);
        char tag[8];std::uint32_t count{};
        CHECK(in.read(tag,8) && !std::memcmp(tag,"AC6CAB03",8) && in.read(reinterpret_cast<char*>(&count),4) && count%3==0);
        std::vector<float> v(size_t(count)*9);
        CHECK(in.read(reinterpret_cast<char*>(v.data()),std::streamsize(v.size()*4)));
        // How far from the middle, and how much of that may be the bend of a pipe; 2: at both sides, 1: right only, -1: left only.
        const float wall[labels]={.330f,.302f,.271f,.373f,.373f,.373f,.373f,.465f,.275f,.275f,.516f},
                    bend[labels]={.006f,.006f,.006f,.060f,.060f,.060f,.060f,.045f,.045f,.045f,.006f};
        const int side[labels]={2,2,2,-1,-1,-1,-1,2,1,1,2};
        for(int k=0;k<labels;++k){
            int left=0,right=0;
            for(int gy=-1;gy<=1;++gy) for(int gx=-1;gx<=1;++gx){
                const float *a=&at[4*k],*s=&size[4*k],px=s[0]+.8f*gx*s[2],py=s[1]+.8f*gy*s[3];
                const float x=a[0]+px*a[2]-py*a[3]*hand[k],y=a[1]+px*a[3]+py*a[2]*hand[k];
                for(size_t t=0;t+27<=v.size();t+=27){
                    if(v[t+8]!=0) continue; // part 0: the body
                    float w[3],whole=0;
                    for(int i=0;i<3;++i){
                        const float *p=&v[t+9*((i+1)%3)],*q=&v[t+9*((i+2)%3)];
                        w[i]=(p[6]*2048-x)*(q[7]*2048-y)-(p[7]*2048-y)*(q[6]*2048-x);whole+=w[i];
                    }
                    if(std::abs(whole)<1e-6f || w[0]/whole<0 || w[1]/whole<0 || w[2]/whole<0) continue;
                    float place=0;
                    for(int i=0;i<3;++i) place+=w[i]/whole*v[t+9*i];
                    CHECK(std::abs(std::abs(place)-wall[k])<bend[k]);
                    ++(place<0?left:right);
                }
            }
            const int l=side[k]==1?0:9,m=side[k]==-1?0:9;
            if(left!=l || right!=m) std::fprintf(stderr,"label %d: %d left, %d right\n",k,left,right);
            CHECK(left==l && right==m);
        }
        for(size_t t=0;t+27<=v.size();t+=27){
            if(v[t+8]==6) continue; // the screen has a picture of its own
            float p[3][2];
            for(int i=0;i<3;++i) for(int j=0;j<2;++j) p[i][j]=v[t+9*i+6+j]*side4;
            for(size_t k=0;k<drawn.size();++k) if(touch(p,drawn[k])){std::fprintf(stderr,"part %g looks at place %zu\n",v[t+8],k);CHECK(false);}
        }
        // The file: the picture's own blocks at those places, against what is drawn here.
        std::ifstream full;
        if(CabinSharp::open(std::filesystem::path(args[1]).parent_path(),full)){
            std::uint32_t meta[3]{};
            CHECK(full.read(reinterpret_cast<char*>(meta),12) && meta[0]==side4 && meta[2]>=side4*side4);
            std::vector<std::uint8_t> picture(size_t(side4)*side4);
            CHECK(full.read(reinterpret_cast<char*>(picture.data()),std::streamsize(picture.size())));
            Draw draw;
            for(size_t k=0;k<drawn.size();++k){
                const auto& s=drawn[k];
                std::vector<std::uint8_t> blocks;
                for(int y=0;y<s.h;y+=4){const auto* row=&picture[size_t(side4)*(s.y+y)+4*s.x];blocks.insert(blocks.end(),row,row+4*s.w);}
                const auto have=draw(s,int(k),&blocks),want=draw(s,int(k));
                double off=0;
                for(size_t i=0;i<want.size();++i) off+=std::abs(int(have[i])-int(want[i]));
                off/=double(want.size());
                if(off>3) std::fprintf(stderr,"place %zu of cockpit-fine.ac6surf is %.1f away from worn_draw.hpp: prepare it again\n",k,off);
                CHECK(off<=3);
            }
            std::puts("cabin_sharp: cockpit-fine.ac6surf has the labels that are drawn here");
        }
    }
    std::puts("cabin_sharp: the file, the shader texts, the words and their places are right");
}
