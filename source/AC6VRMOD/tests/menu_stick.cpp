// The right stick in the game's menus (menu_stick.hpp), behind MenuPad as in the game, at the rates of the headsets.
#include "menu_stick.hpp"
#include "pad_names.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#e);std::exit(1);}}while(0)
using namespace ac6;
using namespace ac6::controllers;
namespace {
struct Rig {
    MenuPad menu;MenuStick extra;
    Raw hands[2]{};
    unsigned hz;
    double now=1000;
    bool paused{};
    int steps{};XrVector2f last{};bool on{};double began{},length{};
    explicit Rig(unsigned rate):hz(rate){for(auto& h:hands) h.stickValid=true;run(50);}
    XINPUT_GAMEPAD frame(){
        now+=1000./hz;
        auto p=extra.step(menu.read(hands),paused,uint64_t(now));
        const bool cursor=std::abs(int(p.sThumbLX))>19660 || std::abs(int(p.sThumbLY))>19660;
        if(cursor && !on){++steps;began=now;last={p.sThumbLX/32767.f,p.sThumbLY/32767.f};}
        if(!cursor && on) length=now-began;
        on=cursor;
        return p;
    }
    void run(double ms){for(const auto to=now+ms;now<to;) frame();}
    // As a thumb does it: 30 ms out, there for a while, 30 ms back.
    void push(int hand,XrVector2f to,double there){
        for(const auto end=now+30;now<end;){const float k=float(1-(end-now)/30);hands[hand].stick={to.x*k,to.y*k};frame();}
        hands[hand].stick=to;run(there);
        for(const auto end=now+30;now<end;){const float k=float((end-now)/30);hands[hand].stick={to.x*k,to.y*k};frame();}
        hands[hand].stick={};
    }
};
const XrVector2f ways[]{{0,1},{0,-1},{-1,0},{1,0}};
}
int main(){
    // The words under the pages of this MOD name the control that is there: the pad only where a controller has no A and B.
    for(const auto& p:profiles){
        const auto has=[&](Act act){for(const auto& b:p.binds) if(b.act==act && (b.hands==Right || b.hands==Both)) return true;return false;};
        MenuPad menu;Raw hands[2]{};
        hands[1].pad.hasMenu=has(Act::Menu);hands[1].pad.present=has(Act::Pad);
        menu.read(hands);
        CHECK(padForButtons().load()==!has(Act::Primary));
        hands[1].pad={};menu.read(hands);CHECK(!padForButtons().load());
    }
    // The line at the title names the control that gives a Y there, for each controller.
    for(const auto& p:profiles){
        using padnames::Opens;
        std::string_view upper;bool wand=true;
        for(const auto& b:p.binds){if(b.act==Act::Secondary && b.hands&Left) upper=b.control;if(b.act==Act::Primary) wand=false;}
        const auto is=padnames::opens(false,false,wand,padnames::leftB(p.name));
        CHECK(is==(wand?Opens::padUp:upper=="/input/b/click"?Opens::leftB:Opens::y) && (wand || is==Opens::leftB || upper=="/input/y/click"));
        MenuPad menu;Raw hands[2]{};
        for(auto& h:hands){h.pad.present=wand;h.pad.hasMenu=true;h.force=is==Opens::leftB;}
        CHECK(!menu.read(hands).wButtons);
        if(wand){hands[1].pad.at={0,.8f};hands[1].pad.pressed=true;}else hands[0].secondary=true;
        CHECK(menu.read(hands).wButtons==XINPUT_GAMEPAD_Y);
        if(is!=Opens::leftB) continue;
        hands[0].secondary=false;menu.read(hands);hands[1].pad.menu=true;    // the right trackpad of an Index is START, and no Y
        CHECK(menu.read(hands).wButtons==XINPUT_GAMEPAD_START);
    }
    CHECK(padnames::opens(true,true,true,true)==padnames::Opens::key && padnames::opens(false,true,true,true)==padnames::Opens::y);  // what is used now
    for(unsigned hz:{30u,72u,80u,90u,120u,144u}) for(auto way:ways){
        const auto is=[&](XrVector2f v){return v.x==way.x && v.y==way.y;};
        {   // the left stick: as it was
            Rig r(hz);r.push(0,way,100);r.run(200);CHECK(r.steps==1 && std::abs(r.last.x-way.x)+std::abs(r.last.y-way.y)<.7f);
            r.hands[0].stick=way;const auto p=r.frame();CHECK(p.sThumbLX==SHORT(way.x*32767) && p.sThumbLY==SHORT(way.y*32767) && !p.sThumbRX && !p.sThumbRY);
        }
        {   // a flick is one step, long enough for a game at 30 a second to see it, and ends
            Rig r(hz);r.push(1,way,60);r.run(300);CHECK(r.steps==1 && is(r.last) && r.length>=90 && r.length<=140);
            for(int n=2;n<8;++n){r.push(1,way,40);r.run(130);CHECK(r.steps==n && is(r.last));}
            r.push(1,{way.x*.5f,way.y*.5f},60);r.run(300);CHECK(r.steps==7);          // half way is nothing
            r.push(1,{way.x?way.x:.3f,way.y?way.y:-.3f},60);r.run(300);CHECK(r.steps==8 && is(r.last));   // askew
        }
        {   // held it turns the AC and moves no cursor
            Rig r(hz);r.hands[1].stick=way;r.run(400);
            const auto p=r.frame();CHECK(p.sThumbRX==SHORT(way.x*32767) && p.sThumbRY==SHORT(way.y*32767) && !p.sThumbLX && !p.sThumbLY);
            r.hands[1].stick={};r.run(300);CHECK(!r.steps);
        }
        {   // the pause menu: held it is the cursor, once, and nothing more comes with the release; a flick is one step as well
            Rig r(hz);r.paused=true;r.hands[1].stick=way;r.run(700);CHECK(r.steps==1 && is(r.last) && r.on);
            r.hands[1].stick={};r.run(300);CHECK(r.steps==1 && !r.on);
            r.push(1,way,40);r.run(300);CHECK(r.steps==2);
        }
        {   // both: the left hand goes first
            Rig r(hz);r.paused=true;r.hands[0].stick=way;r.hands[1].stick={-way.x,-way.y};r.run(300);CHECK(r.steps==1 && is(r.last));
        }
        {   // held since before the menu, or while it closes: nothing
            Rig r(hz);r.hands[1].stick=way;r.menu.reset();r.extra.reset();r.run(100);r.hands[1].stick={};r.run(300);CHECK(!r.steps);
        }
    }
    for(unsigned hz:{30u,90u}){ // a wand has no stick: nothing of this
        Rig r(hz);for(auto& h:r.hands){h.stickValid=false;h.pad.present=true;}
        r.push(1,{1,0},60);r.run(300);CHECK(!r.steps);
    }
    std::puts("menu stick ok: 6 rates, 4 ways, flick, held, paused, both hands, held since before");
}
