#pragma once
// What a button at the right has just changed (option_pad.hpp, BACKLOG 78 and 92): for three seconds it stands on the centre display
// in the place of the ammunition and in its form: the button's three letters, a small square for each value with the one of now lit, a
// line, and below it the name and the value. AP, ACS, EN and the readings at the left stay. The game's numbers go on behind it, so they
// are right when they come back. English is set in the letters of the instruments, read from their shader so that there is one
// alphabet; Japanese in the medium gothic that comes with Windows, spaced a little, as the game sets its own lines there.
#include "ally_notice.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace ac6 {
struct OptionWords {
    // Three rows of a picture with 3.5 pixels to the millimetre: the letters of the button, the name, the value. The last two stand on
    // one line of the display, the name from its left end, the value to its right end. Or a list (LEVER DETACH, 190): three rows below the
    // letters, each on a line of its own, all from the left end.
    static constexpr int w=1024,code=44,line=78,rows=3,h=code+rows*line;
    static constexpr std::wstring_view list=L"\n03";              // how the words of a list end: no values, three lines
    static constexpr float scale=3.5f,left=9,right=1011;         // pixels from the left edge: where the two ends of the line are
    static constexpr float tag=9.6f,latin=10.5f,kanji=17.5f;     // height of the letters, millimetres; 16.5 are a degree there
    struct Path {int a[4];};
    // The alphabet of startup_panel.hpp and purge_label.hpp: strokes in hundredths of the height, y down.
    struct Letters {
        static constexpr char order[]="STANDBYREOLICFPGHMUWKVX2Q/5+-%Z4";
        std::array<std::vector<Path>,sizeof(order)-1> of;
        static std::vector<Path> table(std::string_view text,std::string_view name){
            std::vector<Path> out;
            size_t at=text.find(name),end=at==text.npos?at:text.find("};",at);
            while(at!=text.npos){
                at=text.find("int4(",at);
                if(at==text.npos || at>end) break;
                at+=5;
                Path p{};
                for(int& n:p.a){
                    n=int(std::strtol(text.data()+at,nullptr,10));
                    while(at<end && text[at]!=',' && text[at]!=')') ++at;
                    ++at;
                }
                out.push_back(p);
            }
            return out;
        }
        Letters(){
            const auto first=table(startupPanelShader,"panelPaths[66]"),more=table(purgeLabelShader,"purgePaths[32]");
            if(first.size()!=66 || more.size()!=32) return;
            constexpr int from[]={0,9,11,15,20,26,34,37,44,48,56,58,59,66},next[]={0,9,12,16,21,25,28,30,32};
            const auto part=[](const std::vector<Path>& v,int a,int b){return std::vector<Path>(v.begin()+a,v.begin()+b);};
            for(int k=0;k<13;++k) of[size_t(k)]=part(first,from[k],from[k+1]);
            of[13]=part(first,from[8],from[9]-1);       // F: E without its foot
            of[14]=part(first,from[7],from[8]-1);       // P: R without its leg
            for(int k=0;k<8;++k) of[size_t(15+k)]=part(more,next[k],next[k+1]);
            of[24]=of[9];                                // Q: O with a tail, as on the cap of CQC
            of[24].push_back({{62,58,106,100}});
            of[25]={{{14,104,76,-4}}};
            of[23]={{{-29,29,-21,-21}},{{29,8,83,8}},{{-83,29,21,-21}},{{104,29,104,38}},{{104,38,8,92}},{{8,92,104,92}}};
            of[26]={{{104,8,8,8}},{{8,8,8,46}},{{8,46,81,46}},{{-81,69,23,-23}},{{-81,69,23,23}},{{81,92,8,92}}};
            of[27]={{{16,50,96,50}},{{56,10,56,90}}};
            of[28]={{{16,50,96,50}}};
            of[29]={{{22,96,90,4}}};
            for(const int right:{0,1}) for(const int x:{-13,13}) for(const int y:{-13,13}) of[29].push_back({{right?-91:-21,right?79:21,x,y}});
            of[30]={{{8,8,104,8}},{{104,8,8,92}},{{8,92,104,92}}};
            of[31]={{{80,92,80,8}},{{80,8,8,66}},{{8,66,104,66}}};      // of 40 cm
        }
        // Number of the letter, -1 a space, -2 not in it. The digits 0 and 1 are the letters O and I.
        static int find(wchar_t c){
            if(c==L' ') return -1;
            if(c>=L'a' && c<=L'z') c=wchar_t(c-L'a'+L'A');
            if(c==L'0') c=L'O';
            if(c==L'1') c=L'I';
            for(int k=0;k<int(sizeof(order)-1);++k) if(wchar_t(order[k])==c) return k;
            return -2;
        }
        static float advance(int id){return id==11?58.f:id==-1?74.f:id==25?118.f:132.f;}
        static float distance(float x,float y,const Path& p){
            const float a=float(p.a[0]),b=float(p.a[1]),c=float(p.a[2]),d=float(p.a[3]);
            if(a<0){
                const float qx=(x+a)*(c<0?-1.f:1.f),qy=(y-b)*(d<0?-1.f:1.f),r=std::abs(c);
                if(std::min(qx,qy)>=0) return std::abs(std::hypot(qx,qy)-r);
                return qx>qy?std::hypot(qx-r,qy):std::hypot(qx,qy-r);
            }
            const float vx=c-a,vy=d-b,t=std::clamp(((x-a)*vx+(y-b)*vy)/(vx*vx+vy*vy),0.f,1.f);
            return std::hypot(x-a-t*vx,y-b-t*vy);
        }
    };
    static const Letters& letters(){static const Letters l;return l;}
    // One line, from the left end or to the right one. False: a letter is not in the alphabet, or there is no room.
    static bool instrument(std::vector<unsigned char>& out,std::wstring_view text,int top,int row,float high,float weight,bool end){
        const auto& all=letters();
        float whole=-20;
        for(const wchar_t c:text){
            const int id=Letters::find(c);
            if(id==-2 || id>=0 && all.of[size_t(id)].empty()) return false;
            whole+=Letters::advance(id);
        }
        const float unit=high*scale/100,y0=float(top)+.5f*(float(row)-100*unit);
        float x0=end?right-whole*unit:left;
        if(whole*unit>right-left) return false;
        for(const wchar_t c:text){
            const int id=Letters::find(c);
            const float at=x0;
            if(id>=0) for(int y=std::max(top,int(y0-10));y<std::min(top+row,int(y0+100*unit+10));++y)
                for(int x=std::max(0,int(at-10));x<std::min(w,int(at+112*unit+10));++x){
                    float near_=1e9f;
                    for(const auto& p:all.of[size_t(id)]) near_=std::min(near_,Letters::distance((float(x)+.5f-at)/unit,(float(y)+.5f-y0)/unit,p));
                    auto& to=out[size_t(y)*w+size_t(x)];
                    to=std::max(to,static_cast<unsigned char>(255*std::clamp(.5f+(weight-near_)*unit,0.f,1.f)));
                }
            x0+=Letters::advance(id)*unit;
        }
        return true;
    }
    // The same by a font of Windows, spaced by a twelfth of its size.
    static bool gothic(std::vector<unsigned char>& out,std::wstring_view text,int top,int row,float high,bool end){
        const HDC dc=text.empty()?nullptr:CreateCompatibleDC(nullptr);
        if(!dc) return false;
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-row,1,32,BI_RGB};
        void* bits=nullptr;
        const HBITMAP bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        const HGDIOBJ old=bmp?SelectObject(dc,bmp):nullptr;
        const int size=int(std::lround(high*scale)),between=size/12;
        const HFONT f=CreateFontW(-size,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                                  ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Yu Gothic Medium");
        const HGDIOBJ prior=f?SelectObject(dc,f):nullptr;
        SIZE dim{};
        bool ok=old && bits && prior && PatBlt(dc,0,0,w,row,BLACKNESS) && SetTextCharacterExtra(dc,between)!=int(0x80000000) &&
                GetTextExtentPoint32W(dc,text.data(),int(text.size()),&dim) && dim.cx>0;
        SetTextColor(dc,RGB(255,255,255));
        SetBkMode(dc,TRANSPARENT);
        const int wide=int(dim.cx)-between;
        ok=ok && wide<=int(right-left) &&
           TextOutW(dc,end?int(right)-wide:int(left),(row-int(dim.cy))/2,text.data(),int(text.size())) && GdiFlush();
        if(ok) for(size_t i=0;i<size_t(w)*size_t(row);++i) out[size_t(top)*w+i]=static_cast<const unsigned char*>(bits)[4*i+1];
        if(prior) SelectObject(dc,prior);
        if(f) DeleteObject(f);
        if(old) SelectObject(dc,old);
        if(bmp) DeleteObject(bmp);
        DeleteDC(dc);
        return ok;
    }
    // Coverage. `text`: the letters of the button, the name, the value, each with a line feed after it, then two digits: how many
    // values there are and which of them it is now, from 0. They go to `say`. Empty when it cannot be drawn.
    static std::vector<unsigned char> draw(std::wstring_view text,float (&say)[2]){
        std::vector<unsigned char> out(size_t(w)*h);
        const bool all=text.ends_with(list);
        const int count=all?rows:2;
        std::wstring_view part[1+rows];
        for(int k=0;k<=count;++k){
            const auto cut=text.find(L'\n');
            if(cut==text.npos || !cut) return {};
            part[k]=text.substr(0,cut);
            text.remove_prefix(cut+1);
        }
        if(text.size()!=2 || text[0]<L'0' || text[0]>L'9' || text[1]<L'0' || text[1]>L'9') return {};
        for(int k=0;k<2;++k) say[k]=float(text[size_t(k)]-L'0');
        if(!instrument(out,part[0],0,code,tag,7.6f,false)) return {};
        for(int k=0;k<count;++k){
            const int top=code+k*line;
            const bool end=!all && k==1;
            if(!(instrument(out,part[1+k],top,line,latin,7.4f,end) || gothic(out,part[1+k],top,line,kanji,end))) return {};
        }
        return out;
    }
};

// After allyAlertShader, whose constants and picture it shares. alert.z: how many values there are, alert.w: which one it is. None and 3: a list.
inline constexpr char optionWordsShader[]=R"hlsl(
struct OnPanel { float4 clip:SV_Position; float2 mm:TEXCOORD; };
// Of the centre display, whose middle line is x=0; y from just below the ticks of EN down. The four readings of the weapons, which reach to 84.
static const float2 optionLow=float2(-10,4),optionHigh=float2(290,85);
OnPanel optionVs(uint id:SV_VertexID){
    OnPanel v;
    v.mm=lerp(optionLow,optionHigh,float2(id&1,id>>1));
    float2 uv=(v.mm+float2(308.06,143.56))/float2(616.13,232.3);
    // The centre display of CAB03, a millimetre in front of its glass.
    float3 delta=float3(-.30807,.74289,.562389)+float3(.616128,0,0)*uv.x+float3(0,-.227861,-.045105)*uv.y
                 +float3(0,.19418,-.98097)*.001-origin.xyz;
    float z=dot(delta,forwardAxis.xyz),x=dot(delta,rightAxis.xyz),y=dot(delta,upAxis.xyz);
    v.clip=float4((2*x-(frustum.y+frustum.x)*z)/(frustum.y-frustum.x),
                  (2*y-(frustum.z+frustum.w)*z)/(frustum.z-frustum.w),
                  (z-.025)*1.00250627,z);
    return v;
}
// How much of this pixel is in a box; d: from its middle, half_: half its size.
float optionBox(float2 d,float2 half_,float aa){d=half_-abs(d);return saturate(.5+d.x/aa)*saturate(.5+d.y/aa);}
float4 optionPs(OnPanel v):SV_Target {
    float shown=min(smoothstep(.03,.12,alert.x),smoothstep(0,.14,alert.y));
    float2 mm=v.mm;
    float aa=max(.05,max(fwidth(mm.x),fwidth(mm.y)));
    // The picture has more pixels than the eye gets: four looks at it. x: the letters of the button and the name, y: the value.
    float2 ink=0;
    const bool list=alert.z<.5 && alert.w>2.5;
    [unroll] for(uint i=0;i<4;++i){
        float2 at=mm+(float2(i&1,i>>1)-.5)*.5*aa;
        float x=(at.x+5.57)*3.5,high=(at.y-14)*3.5,low=(at.y-40)*3.5;
        if(x>0 && x<1024){
            if(abs(high)<21) ink.x+=.25*notice.SampleLevel(smooth,float2(x/1024,(22+high)/278),0);
            if(list){
                // 19.5 mm from line to line. The Japanese letters lie from 33 pixels above the middle of their row to 25 below it.
                float row=clamp(floor((at.y-25.5)/19.5),0,2),from=(at.y-36-19.5*row)*3.5;
                if(abs(from)<33) ink.x+=.25*notice.SampleLevel(smooth,float2(x/1024,(79+78*row+from)/278),0);
            }else if(abs(low)<38) ink+=.25*float2(notice.SampleLevel(smooth,float2(x/1024,(83+low)/278),0),
                                                  notice.SampleLevel(smooth,float2(x/1024,(161+low)/278),0));
        }
    }
    float rule=optionBox(mm-float2(140,24.5),float2(144,.5),aa);
    // The squares, 13 mm apart, the last one ends with the line. None for what has no values.
    float lit=0,dim=0;
    if(alert.z>.5){
        float k=floor((mm.x-284+13*alert.z)/13);
        if(k>=0 && k<alert.z){
            float2 d=mm-float2(284-13*(alert.z-k)+8,14);
            float full=optionBox(d,float2(5,4),aa);
            if(abs(k-alert.w)<.5) lit=full; else dim=full-optionBox(d,float2(4.3,3.3),aa);
        }
    }
    const float3 ice=float3(.54,.95,1),amber=float3(1,.52,.10),pale=float3(.80,.93,.95);
    float3 c=(pale*max(ink.x,.8*rule)+amber*max(ink.y,lit)+ice*.45*dim)*shown;
    float cover=saturate(max(max(ink.x,ink.y),max(max(rule,lit),.65*dim)))*shown;
    if(cover+dot(c,1)<=0) discard;
    if(origin.w<.5) c=pow(saturate(c),1/2.2);
    return float4(c,cover);
}
)hlsl";

class OptionSay {
    static std::string source(){return AllyNotice::source()+optionWordsShader;}
    WordPlate plate{WordKind{OptionWords::w,OptionWords::h,&OptionWords::draw,&OptionSay::source,"optionVs","optionPs"}};
    std::wstring words,kept;    // kept: they stay as long as the reason for them does
    std::wstring seen;          // what stands there
    bool due{},open_{};
    long long now{},since{},pressed{};
    bool stays() const {return open_ && !due && !kept.empty() && words==kept;}
    static std::wstring lines(std::wstring_view code,std::wstring_view what,std::wstring_view value,int count,int at){
        std::wstring all{code};
        all.append(1,L'\n').append(what).append(1,L'\n').append(value).append(1,L'\n');
        return all.append(1,wchar_t(L'0'+std::clamp(count,0,9))).append(1,wchar_t(L'0'+std::clamp(at,0,9)));
    }
    void keep(std::wstring next){
        const bool was=stays();
        // From one list to another it is mostly one line that is new: the others stand still, and nothing goes out in between.
        if(open_ && words==kept && seen.ends_with(OptionWords::list) && next.ends_with(OptionWords::list)){
            words=kept=std::move(next);
            due=true;pressed=now;
            return;
        }
        if(due && words==kept) due=false;
        kept=std::move(next);
        if(was) pressed=now-(long long)((seconds-closing)*1e9f);        // and out they go
    }
public:
    static constexpr float seconds=3,closing=.14f;
    static std::string shader(){return source();}
    bool open(ID3D12Device* d,DXGI_FORMAT format){return plate.open(d,format);}
    // A button has been pushed. Another one within the three seconds: its words, and three seconds again.
    // `count` values, now it is number `at`; none for a button that has no values.
    void say(std::wstring_view code,std::wstring_view what,std::wstring_view value,int count=0,int at=0){
        if(stays()) pressed=now;            // until the new ones are drawn
        words=lines(code,what,value,count,at);
        due=!what.empty();
    }
    // Words that stay until this is called with none. What a button says meanwhile goes over them for its three seconds.
    void stand(std::wstring_view code,std::wstring_view what){keep(code.empty()?std::wstring{}:lines(code,what,L" ",0,0));}
    // The same with three lines at once. With only the first of them it is as above.
    void stand(std::wstring_view code,const std::array<std::wstring_view,OptionWords::rows>& what){
        if(code.empty() || what[1].empty() || what[2].empty()){stand(code,what[0]);return;}
        std::wstring all{code};
        for(const auto line:what) all.append(1,L'\n').append(line);
        keep(all.append(OptionWords::list));
    }
    void clear(){due=open_=false;}
    // Every pair of eyes. ns: the time of the picture.
    void update(long long ns){
        now=ns;
        if(!kept.empty() && !due && words!=kept && left()<.30f || !kept.empty() && !due && !open_){words=kept;due=true;}
        if(due) plate.want(words);
        if(open_ && left()<=0) open_=false;
    }
    // Before the cabin. The words are made beside the drawing and take a frame or two; until then what stands there goes on.
    void copy(ID3D12GraphicsCommandList* l,int slot){
        plate.copy(l,slot);
        if(!due || !plate.shows(words)) return;
        due=false;
        seen=words;
        if(!open_) since=now;
        open_=true;pressed=now;
    }
    float age() const {return float(now-since)*1e-9f;}
    float left() const {return stays()?seconds:open_?seconds-float(now-pressed)*1e-9f:0.f;}
    // How far the readings of the weapons under it are out, for the shader of the cabin.
    float shade() const {return open_?std::clamp(std::min(age()/.08f,(left()+.02f)/closing),0.f,1.f):0.f;}
    void draw(ID3D12GraphicsCommandList* l,const float* view){if(open_ && left()>0) plate.draw(l,view,age(),left());}
};
}  // namespace ac6
