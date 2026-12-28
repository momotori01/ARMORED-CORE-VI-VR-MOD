// The nine buttons at the right (docs/cabin_functions.md): the finger, the lamps, the caps of the mesh, and the two lines on the centre display.
// option_pad_test [cockpit.ac6mesh [folder for the pictures of the lines]]
#include "option_pad.hpp"
#include "detach_words.hpp"
#include "option_words.hpp"
#include "pause_settings.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <string>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"option_pad line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace ervr {
void Log(LogLevel,const char* text,...){std::fprintf(stderr,"%s\n",text);}
}
using namespace ac6;
using P=OptionPad;
namespace {
constexpr float deep=.0165f;     // the finger goes on when the cap has stopped
struct Rig {
    P pad;
    GlovePose raw[2]{},shown[2]{};
    float dt=1/90.f;
    int count=0,last=-1,hand=-1;
    static GlovePose at(Vec tip,int hand,float index=.15f){
        GlovePose g{};
        g.visible=true;g.index=index;
        g.basis.position=minus(tip,Ignition::fingertip(g,hand));
        return g;
    }
    // `depth` metres past the face of a cap, off its middle by `side` to the right and `up`.
    void on(int h,int k,float depth,float side=0,float up=0,float index=.15f){
        raw[h]=at(plus(plus(plus(P::face(k),scale(P::push,depth)),{side,0,0}),scale(P::up,up)),h,index);
    }
    bool frame(bool live=true){
        shown[0]=raw[0];shown[1]=raw[1];
        pad.update(shown,dt,live);
        CHECK((pad.pressed>=0)==(pad.by>=0));
        if(pad.pressed<0) return false;
        ++count;last=pad.pressed;hand=pad.by;pad.pressed=-1;
        return true;
    }
    void push(int h,int k,float speed=.3f,float from=.05f,float side=0,float up=0){
        for(float z=-from;z<deep;z+=speed*dt){on(h,k,z,side,up);frame();}
        on(h,k,deep,side,up);frame();
        for(float z=deep;z>-from;z-=speed*dt){on(h,k,z,side,up);frame();}
    }
};
void presses(){
    for(int hz:{45,60,72,90,120,144}) for(float speed:{.1f,.3f,.6f}) for(int h:{0,1}){
        Rig r;
        r.dt=1.f/hz;
        int n=0;
        for(int round=0;round<2;++round) for(int k=0;k<P::Count;++k){
            r.push(h,k,speed);
            CHECK(r.count==++n && r.last==k && r.hand==h);
        }
        // One after the other without going far: 25 mm off the caps are enough.
        for(int k=0;k<P::Count;++k){r.push(h,k,speed,.025f);CHECK(r.count==++n && r.last==k);}
        // Off the middle, as far as a fingertip that means this one.
        for(int k=0;k<P::Count;++k) for(auto [x,y]:{std::pair{.006f,0.f},{-.006f,0.f},{0.f,.006f},{.004f,-.005f}}){
            r.push(h,k,speed,.05f,x,y);
            CHECK(r.count==++n && r.last==k);
        }
    }
    Rig r;
    // Held down: once. Half way and back: nothing, also many times.
    r.on(1,4,-.05f);r.frame();
    r.on(1,4,-.01f);r.frame();
    for(int n=0;n<300;++n){r.on(1,4,deep);r.frame();}
    CHECK(r.count==1 && r.pad.over==4 && r.pad.travel==1);
    for(int n=0;n<20;++n){r.on(1,4,n%2?.004f:deep);r.frame();}
    CHECK(r.count==1);
    r.on(1,4,-.03f);r.frame();
    for(int n=0;n<20;++n){r.on(1,4,n%2?.0025f:-.009f);r.frame();}
    CHECK(r.count==1 && r.pad.travel<1);
    for(int k=0;k<P::Count;++k) for(int h:{0,1}){
        // It lags behind the finger, falls to its stop at 3.5 mm, and comes up when the finger is drawn back 5 mm. Not by a tremble.
        r=Rig{};
        r.on(h,k,-.05f);r.frame();r.on(h,k,-.01f);r.frame();
        r.on(h,k,.0030f);r.frame();
        CHECK(!r.count && r.pad.travel>.5f && r.pad.travel<.65f);
        r.on(h,k,.0036f);r.frame();
        CHECK(r.count==1 && r.pad.travel==1);
        for(int n=0;n<200;++n){r.on(h,k,.020f+.0024f*std::sin(n*.7f));r.frame();CHECK(r.count==1 && r.pad.travel==1);}
        r.on(h,k,.0170f);r.frame();
        CHECK(r.pad.travel==0 && r.count==1);
        // Behind the panel, to and fro as far as it likes: it stays up. In front of the face by 3 mm, it can be pushed again.
        for(int n=0;n<40;++n){r.on(h,k,n%2?-.0025f:.045f);r.frame();}
        CHECK(r.count==1 && r.pad.travel==0);
        r.on(h,k,-.0035f);r.frame();r.on(h,k,.0040f);r.frame();
        CHECK(r.count==2 && r.pad.travel==1);
    }
    std::puts("PASS nine buttons, both hands, 45 to 144 Hz, once a push");
}
void strays(){
    // Over from one button to the next while it is down, or low over the caps from any side: nothing.
    for(int h:{0,1}) for(int from=0;from<P::Count;++from) for(int to=0;to<P::Count;++to) if(from!=to){
        Rig r;
        r.on(h,from,-.05f);r.frame();
        r.on(h,from,-.012f);r.frame();
        r.on(h,from,deep);r.frame();
        CHECK(r.count==1 && r.last==from);
        const Vec a=P::face(from),b=P::face(to);
        for(int n=0;n<=40;++n){r.raw[h]=Rig::at(plus(plus(a,scale(minus(b,a),n/40.f)),scale(P::push,deep)),h);r.frame();}
        for(int n=0;n<10;++n) r.frame();
        CHECK(r.count==1);
    }
    for(int h:{0,1}) for(float depth:{-.004f,.004f,.012f,deep}) for(int way=0;way<4;++way){
        Rig r;
        for(int n=0;n<=200;++n){
            const float s=-.1f+n*.001f;
            const Vec off=way==0?Vec{s,0,0}:way==1?Vec{-s,0,0}:scale(P::up,way==2?s:-s);
            r.raw[h]=Rig::at(plus(plus(P::face(4),off),scale(P::push,depth)),h);
            r.frame();
        }
        CHECK(!r.count);
    }
    // From behind, a fist, two fingers, a pause in the middle, a hand that is lost.
    for(int k=0;k<P::Count;++k){
        Rig r;
        for(float z=.08f;z>-.05f;z-=.002f){r.on(1,k,z);r.frame();}
        for(float z=-.05f;z<deep;z+=.003f){r.on(1,k,z,0,0,1);r.frame();}
        CHECK(!r.count);
        r=Rig{};
        // Both hands on one: one push.
        for(float z=-.05f;z<deep;z+=.003f){r.on(1,k,z);r.on(0,k,z-.006f);r.frame();}
        for(int n=0;n<20;++n) r.frame();
        CHECK(r.count==1 && r.last==k && r.hand==1);
        r=Rig{};
        for(float z=-.05f;z<.003f;z+=.003f){r.on(1,k,z);r.frame();}
        r.frame(false);
        CHECK(r.pad.over==-1 && !r.pad.travel);
        for(int n=0;n<20;++n){r.on(1,k,deep);r.frame();}
        CHECK(!r.count);
        r=Rig{};
        for(float z=-.05f;z<.003f;z+=.003f){r.on(1,k,z);r.frame();}
        r.raw[1]={};r.frame();
        for(int n=0;n<20;++n){r.on(1,k,deep);r.frame();}
        CHECK(!r.count);
    }
    // The buttons of the desk around it keep to themselves: a finger on ACCESS, AUTO SCAN or the switches never touches one.
    for(const Vec other:{Vec{.357082f,.6587745f,.4900075f},{.357082f,.6403855f,.4733795f}}) for(int h:{0,1}){
        Rig r;
        for(float z=-.05f;z<.03f;z+=.002f){r.raw[h]=Rig::at(plus(other,scale(P::push,z)),h);r.frame();}
        CHECK(!r.count && r.pad.over==-1);
    }
    std::puts("PASS strays: sideways, from behind, two fingers, a fist, a pause, a lost hand, the neighbours");
}
void constants(){
    for(int k=-1;k<P::Count;++k) for(unsigned lit=0;lit<512;++lit) for(float t:{0.f,.37f,1.f}){
        P p;
        p.lit=lit;p.over=k;p.travel=t;
        const float f=p.packed(true);
        const auto s=unsigned(f);
        CHECK(f<16777216 && float(s)==f && (s&511u)==lit && ((s>>9)&15u)==unsigned(k+1));
        CHECK(k<0 || std::abs(float((s>>13)&255u)/255-t)<.003f);
        CHECK(!(unsigned(p.packed(false))&511u));
    }
}
void asset(const char* file){
    std::ifstream in(file,std::ios::binary);
    char tag[8]{};
    unsigned n{};
    CHECK(in.read(tag,8) && in.read(reinterpret_cast<char*>(&n),4) && n==PurgeMount::stockVertices);
    std::vector<PurgeMount::Vertex> raw(n);
    CHECK(in.read(reinterpret_cast<char*>(raw.data()),std::streamsize(n*sizeof(raw[0]))));
    auto other=raw;
    other[3*33910+5].pos.x+=.02f;
    CHECK(!P::map(other) && other[3*33606].part==0);
    auto mapped=raw;
    CHECK(P::map(mapped));
    Vec low[9],high[9];
    int corners[9]{};
    for(unsigned i=0;i<n;++i) if(mapped[i].part!=raw[i].part){
        const int k=int(mapped[i].part)-P::firstPart;
        CHECK(k>=0 && k<9);
        if(!corners[k]++) low[k]=high[k]=raw[i].pos;
        low[k]={std::min(low[k].x,raw[i].pos.x),std::min(low[k].y,raw[i].pos.y),std::min(low[k].z,raw[i].pos.z)};
        high[k]={std::max(high[k].x,raw[i].pos.x),std::max(high[k].y,raw[i].pos.y),std::max(high[k].z,raw[i].pos.z)};
    }
    for(int k=0;k<9;++k) CHECK(corners[k]==114 && std::abs(.5f*(low[k].x+high[k].x)-P::face(k).x)<.0002f && std::abs(high[k].y-low[k].y-.0149f)<.0004f);
    std::puts("PASS CAB03: nine caps, 38 triangles each");
}
void lines(const char* folder){
    CHECK(!OptionWords::letters().of[0].empty());
    std::set<std::wstring> seen;
    float least=1000;
    using W=OptionWords;
    const auto draw=[&](const options::Told& t,const std::string& name){
        std::wstring text=std::wstring(t.code)+L'\n'+std::wstring(t.what)+L'\n'+std::wstring(t.value)+L'\n';
        text+=wchar_t(L'0'+t.count);
        text+=wchar_t(L'0'+t.at);
        CHECK(bool(t) && t.code.size()==3 && !t.value.empty() && seen.insert(text).second);
        float say[2]{-1,-1};
        const auto ink=W::draw(text,say);
        CHECK(ink.size()==size_t(W::w)*W::h && say[0]==t.count && say[1]==t.at);
        // Every row is there and whole: nothing touches its edge. The letters and the name begin at the left end of the line, the
        // value ends at the right one, and on the display, where they stand on one line, there are 10 mm between the two at least.
        const int from[]={0,W::code,W::code+W::line,W::h};
        int low[3],high[3];
        for(int r=0;r<3;++r){
            low[r]=W::w;high[r]=-1;
            int top=W::h,bottom=-1;
            for(int y=from[r];y<from[r+1];++y) for(int x=0;x<W::w;++x) if(ink[size_t(y)*W::w+size_t(x)]>40){
                low[r]=std::min(low[r],x);high[r]=std::max(high[r],x);
                top=std::min(top,y);bottom=std::max(bottom,y);
            }
            CHECK(high[r]>=0 && low[r]>1 && high[r]<W::w-2 && top>from[r]+1 && bottom<from[r+1]-2);
            const float tall=float(bottom-top+1)/W::scale;
            CHECK(r==0?std::abs(tall-W::tag)<1.6f:tall>8.f && tall<W::kanji+.5f);
        }
        CHECK(std::abs(low[0]-W::left)<8 && std::abs(low[1]-W::left)<14 && std::abs(high[2]-W::right)<14);
        CHECK(low[2]-high[1]>10*W::scale);
        least=std::min(least,float(low[2]-high[1])/W::scale);
        if(folder){
            std::ofstream out(std::string(folder)+"/"+name+"-"+char('0'+t.count)+char('0'+t.at)+".pgm",std::ios::binary);
            out<<"P5\n"<<W::w<<" "<<W::h<<"\n255\n";
            out.write(reinterpret_cast<const char*>(ink.data()),std::streamsize(ink.size()));
        }
    };
    const wchar_t* const caps[]={L"INV",L"TRN",L"STB",L"DMP",L"HED",L"ARM",L"LEG",L"CQC"};
    for(const bool ja:{false,true}){
        for(int k=0;k<8;++k){
            const int row=options::kPad[size_t(k)],count=options::most(options::name(row))+1;
            for(int value=0;value<count;++value){
                const auto t=options::told(row,value,ja);
                if(row==options::StickPitch && value==0) CHECK(t.value==(ja?L"反転":L"Inverted"));
                CHECK(t.code==caps[k] && t.count==count && t.at==(row==options::Steady?options::steadyAt(value):value));     // the Stabilizer: 3 is its second step
                draw(t,std::string(ja?"ja-":"en-")+char('0'+k)+char('0'+value));
            }
            CHECK(!options::told(row,count,ja) && !options::told(row,-1,ja));
        }
        const auto t=options::toldReset(ja);
        CHECK(!t.count);            // nothing to choose from: no squares
        draw(t,ja?"ja-reset":"en-reset");
    }
    std::printf("the narrowest space between a name and its value: %.0f mm\n",least);
    float none[2]{};
    for(const wchar_t* bad:{L"",L"HED",L"HED\nHEAD\n",L"HED\nHEAD\nSHOWN\n2",L"HED\n\nSHOWN\n20",L"HED\nHEAD\nSHOWN\nab"}) CHECK(W::draw(bad,none).empty());
    CHECK(W::draw(L"HED\n"+std::wstring(40,L'M')+L"\nSHOWN\n20",none).empty());      // no room: rather nothing than letters over letters
    // LEVER POSITION SETTING: the words that stay while the side decks are free, and what is said over them at first in Japanese.
    for(const std::wstring line:{L"LEVER POSITION SETTING\nMOVE LEVER\n \n00",L"LEVER POSITION SETTING\nMOVE LEVER\n\u63e1\u3063\u3066\u5de6\u53f3\u3078\n00"}){
        const auto ink=W::draw(line,none);
        CHECK(ink.size()==size_t(W::w)*W::h);
        int high=-1,low=W::w;
        for(int y=0;y<W::code;++y) for(int x=0;x<W::w;++x) if(ink[size_t(y)*W::w+size_t(x)]>40){high=std::max(high,x);low=std::min(low,x);}
        CHECK(low>1 && high<W::w-2);
        for(const wchar_t c:std::wstring_view(L"LEVER POSITION SETTINGMOVE LEVER")) CHECK(OptionWords::Letters::find(c)>-2);
    }
    // LEVER DETACH: three lines at once, each of them there, whole and from the left end, in letters as large as those of every setting.
    for(const bool ja:{false,true}) for(const auto say:{LeverDetach::Say::Take,LeverDetach::Say::Taken}) for(const unsigned missing:{0u,1u,2u}){
        const auto l=detachwords::line(say,missing,ja);
        std::wstring all{l.code};
        for(const auto line:l.what){
            all.append(1,L'\n').append(line);
            if(!ja) for(const wchar_t c:line) CHECK(OptionWords::Letters::find(c)>-2);
        }
        float digits[2]{-1,-1};
        const auto ink=W::draw(all.append(W::list),digits);
        CHECK(ink.size()==size_t(W::w)*W::h && digits[0]==0 && digits[1]==3);
        for(int r=0;r<W::rows;++r){
            const int from=W::code+r*W::line;
            int low=W::w,high=-1,top=W::h,bottom=-1;
            for(int y=from;y<from+W::line;++y) for(int x=0;x<W::w;++x) if(ink[size_t(y)*W::w+size_t(x)]>40){
                low=std::min(low,x);high=std::max(high,x);top=std::min(top,y);bottom=std::max(bottom,y);
            }
            // The display shows the row from 37 pixels above its middle to 29 below: the lines are nearer to each other there.
            CHECK(high>=0 && std::abs(low-W::left)<16 && high<=W::right+4 && top>=from+W::line/2-35 && bottom<=from+W::line/2+26);
            const float tall=float(bottom-top+1)/W::scale;
            CHECK(tall>8.f && tall<W::kanji+.5f);
        }
        if(folder){
            std::ofstream out(std::string(folder)+"/"+(ja?"ja":"en")+"-detach-"+char('0'+int(say))+char('0'+missing)+".pgm",std::ios::binary);
            out<<"P5\n"<<W::w<<" "<<W::h<<"\n255\n";
            out.write(reinterpret_cast<const char*>(ink.data()),std::streamsize(ink.size()));
        }
    }
    CHECK(W::draw(L"LEVER DETACH\nONE\nTWO\n03",none).empty() && W::draw(L"LEVER DETACH\nONE\n\nTWO\n03",none).empty());      // a line is missing
    CHECK(OptionSay::shader().find("/"+std::to_string(W::h)+")")!=std::string::npos);
    // CQC, the eighth: off at first, so that its lamp stands for the near part of the arm being hidden.
    CHECK(options::kPad[7]==options::NearArms && !options::first(options::NearArms) && options::most(options::name(options::NearArms))==1);
    CHECK(options::told(options::NearArms,1,true).value==L"近い所だけ消す" && options::told(options::NearArms,0,true).value==L"そのまま");
    // What is in the arms and on the shoulders goes with them.
    CHECK(options::told(options::Arms,1,true).what==L"腕部・武器" && options::told(options::Arms,1,false).what==L"Arms/weapons");
    // The letters of the instruments: all that the English lines need is in them.
    for(int k=0;k<8;++k) for(int value=0;value<=options::most(options::name(options::kPad[size_t(k)]));++value){
        const auto t=options::told(options::kPad[size_t(k)],value,false);
        for(const auto line:{t.code,t.what,t.value}) for(const wchar_t c:line){
            const int id=OptionWords::Letters::find(c);
            CHECK(id>-2 && (id<0 || !OptionWords::letters().of[size_t(id)].empty()));
        }
    }
    // The steps of DMP are told as what they are (175).
    for(const bool ja:{false,true}) for(const auto [value,cm]:{std::pair{1,L"10"},std::pair{2,L"20"},std::pair{3,L"40"}})
        CHECK(options::told(options::HeadBob,value,ja).value.find(cm)!=std::wstring::npos);
    const auto text=OptionSay::shader();
    for(auto [entry,target]:{std::pair{"optionVs","vs_5_0"},std::pair{"optionPs","ps_5_0"}}){
        Microsoft::WRL::ComPtr<ID3DBlob> code,error;
        const auto hr=D3DCompile(text.data(),text.size(),entry,nullptr,nullptr,entry,target,0,0,&code,&error);
        if(FAILED(hr) && error) std::fputs(static_cast<const char*>(error->GetBufferPointer()),stderr);
        CHECK(SUCCEEDED(hr));
    }
    std::puts("PASS the field of every button, English in the letters of the instruments, Japanese, all within its line; the shaders compile");
}
}
int main(int argc,char** argv){
    presses();strays();constants();
    if(argc>1) asset(argv[1]);
    lines(argc>2?argv[2]:nullptr);
}
