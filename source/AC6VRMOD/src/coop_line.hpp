#pragma once
// What the co-op tells the pilot in a mission (BACKLOG 59: the host is gone): a plate on the front monitor where the alert of
// the friendly protection stands, which waits meanwhile. It has a light of its own: it is read in the dark after a kill,
// before the start, too; in a cutscene it waits. It opens once for each `number`; the seconds in the text only change the words.
#include "ally_notice.hpp"
#include "coop_notice.hpp"

namespace ac6 {
struct CoopWords {
    static constexpr int w=1024,row=80,h=2*row;
    // One sentence a line.
    static std::vector<std::wstring> lines(std::wstring_view text){
        size_t at=text.find(L'\u3002');
        if(at==text.npos){at=text.find(L". ");if(at!=text.npos) ++at;}
        else ++at;
        std::vector<std::wstring> out;
        const auto add=[&](std::wstring_view s){
            while(!s.empty() && (s.front()==L' ' || s.front()==L'\u3000')) s.remove_prefix(1);
            while(!s.empty() && (s.back()==L' ' || s.back()==L'\u3000')) s.remove_suffix(1);
            if(!s.empty()) out.emplace_back(s);
        };
        add(text.substr(0,at));
        if(at<text.size()) add(text.substr(at));
        return out;
    }
    // Coverage, both lines alike in size, each in the middle of its row. say: units of the plate per pixel, number of lines.
    static std::vector<unsigned char> draw(std::wstring_view text,float (&say)[2]){
        std::vector<unsigned char> out;
        const auto words=lines(text);
        const HDC dc=words.empty()?nullptr:CreateCompatibleDC(nullptr);
        if(!dc) return out;
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        void* bits=nullptr;
        const HBITMAP bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        const HGDIOBJ old=bmp?SelectObject(dc,bmp):nullptr;
        bool ok=old && bits && PatBlt(dc,0,0,w,h,BLACKNESS);
        SetTextColor(dc,RGB(255,255,255));
        SetBkMode(dc,TRANSPARENT);
        int size=62;
        for(bool drawn=false;ok && !drawn;){
            const HFONT f=CreateFontW(-size,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                                      ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Yu Gothic UI");
            const HGDIOBJ prior=f?SelectObject(dc,f):nullptr;
            ok=prior!=nullptr;
            long widest=0;
            std::vector<SIZE> dim(words.size());
            for(size_t i=0;ok && i<words.size();++i){
                ok=GetTextExtentPoint32W(dc,words[i].data(),int(words[i].size()),&dim[i]);
                widest=std::max(widest,dim[i].cx);
            }
            drawn=widest<=w-16 || size<=8;
            if(ok && drawn){
                for(size_t i=0;ok && i<words.size();++i)
                    ok=TextOutW(dc,(w-dim[i].cx)/2,int(i)*row+(row-dim[i].cy)/2,words[i].data(),int(words[i].size()));
                // A letter is 1.35 degrees high; a very long line gets smaller ones.
                say[0]=std::min(31.f/float(size),484.f/float(std::max(1L,widest)));
                say[1]=float(words.size());
            }
            if(prior) SelectObject(dc,prior);
            if(f) DeleteObject(f);
            size=std::max(8,std::min(size-1,int(float(size)*float(w-16)/float(std::max(1L,widest)))));
        }
        ok=ok && GdiFlush();
        if(ok){
            out.resize(size_t(w)*h);
            const auto* from=static_cast<const unsigned char*>(bits);
            for(size_t i=0;i<out.size();++i) out[i]=from[4*i+1];
        }
        if(old) SelectObject(dc,old);
        if(bmp) DeleteObject(bmp);
        DeleteDC(dc);
        return out;
    }
};

// After allyAlertShader, whose plate and vertex shader it shares.
inline constexpr char coopLineShader[]=R"hlsl(
float4 linePs(Varying v):SV_Target {
    // Now: seconds since it came, seconds left, units a pixel of the picture, lines.
    float open_=min(smoothstep(0,.14,alert.x),smoothstep(0,.16,alert.y));
    float write=min(smoothstep(.10,.24,alert.x),smoothstep(.06,.16,alert.y));
    float2 p=v.mm;
    float aa=max(.2,max(fwidth(p.x),fwidth(p.y)));
    float pitch=80*alert.z,tall=.5*pitch*alert.w;
    float2 half_=float2(plate.x,(tall+15)*open_),d=half_-abs(p);
    float inside=saturate(.5+min(d.x,d.y)/aa)*saturate(.5+(d.x+d.y-9)/aa*.7);      // cut corners
    if(inside<=0 || alert.y<=0) discard;
    float lines=saturate(.5+(1.8-d.y)/aa);
    float marks=saturate(.5+(3.2-abs(d.x-9.5))/aa)*saturate(.5+(d.y-9)/aa);        // a bar at both ends
    // The picture has more pixels than the eye gets: four looks at it.
    float ink=0;
    [unroll] for(uint i=0;i<4;++i){
        float2 q=p+(float2(i&1,i>>1)-.5)*.5*aa;
        float2 at=float2(512+q.x/alert.z,(tall-q.y)/alert.z);
        if(at.x>0 && at.x<1024 && at.y>0 && at.y<80*alert.w) ink+=.25*notice.SampleLevel(smooth,at/float2(1024,160),0);
    }
    ink*=write;
    const float3 amber=float3(1,.42,.075),pale=float3(1,.86,.66);
    float3 c=amber*(lines*.62+marks*.80)+pale*ink+amber*.012;
    float cover=inside*max(.74,saturate(max(lines*.8+marks,ink)));
    if(origin.w<.5) c=pow(saturate(c),1/2.2);
    return float4(c*inside,cover);
}
)hlsl";

class CoopLine {
    static std::string source(){return AllyNotice::source()+coopLineShader;}
    WordPlate plate{WordKind{CoopWords::w,CoopWords::h,&CoopWords::draw,&CoopLine::source,"alertVs","linePs"}};
    coopnotice::View told;
    long long now{},since{},gone{};
    bool open_{},due{};
    static constexpr float closing=.16f;
public:
    static std::string shader(){return source();}
    bool open(ID3D12Device* d,DXGI_FORMAT format){return plate.open(d,format);}
    // Where the plate stands: WordPlate::onDisplay of the core.
    void place(float way){plate.way=way;}
    // Every pair of eyes. ns: the time of the picture.
    void update(const coopnotice::View& v,long long ns){
        now=ns;
        if(!v.text.empty()){
            if(told.text.empty() || told.number!=v.number) due=true;
            plate.want(v.text);
        } else if(!told.text.empty()){
            if(open_){open_=false;gone=now;}
            due=false;
        }
        told=v;
    }
    void copy(ID3D12GraphicsCommandList* l,int slot){
        plate.copy(l,slot);
        // It opens with the words in it: they are made beside the drawing and take a frame or two.
        if(due && plate.shows(told.text)){due=false;open_=true;since=now;}
    }
    float age() const {return float(now-since)*1e-9f;}
    float left() const {return open_?1e3f:gone?closing-float(now-gone)*1e-9f:0.f;}
    bool stands() const {return left()>0;}
    void draw(ID3D12GraphicsCommandList* l,const float* view){if(stands()) plate.draw(l,view,age(),left());}
};
}  // namespace ac6
