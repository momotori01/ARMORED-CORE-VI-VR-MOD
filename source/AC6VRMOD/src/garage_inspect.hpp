#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <span>
#include <string_view>

namespace ac6::inspect {
// A human reviewer selects the highlighted row on the fresh game image.
// No arbitrary keycodes, no strings mapping to purchases or equipment.
enum class Key:unsigned { None,Up,Down,Left,Right,Design,Assembly,Core,AcTest,Operation,OperationTest,TestDialog,SelectYes };
inline constexpr bool dialog(Key k){return k==Key::SelectYes || k==Key::TestDialog;}
struct Crop {unsigned x{},y{},w{},h{};};
struct Command {Key key{}; Crop area{},option{};};
// Additional steps are available only after the reviewed OPERATION route.
// The file never supplies a key or rectangle. Hashes bind the exact reviewed
// RGB crops to this ticket and are not a substitute for the UI review.
struct Trainer {
    static constexpr unsigned limit=80,base=0x100;
    static constexpr uint64_t validMs=5000;
    struct Row {std::string_view name;Crop a,b;};
    static constexpr Crop ap{120,840,360,74},en{675,906,570,32};
    static constexpr Crop pauseTitle{81,39,174,54},pauseRows{114,123,498,126};
    static constexpr Crop enemyTitle{843,426,234,48},enemyRows{1020,510,264,117};
    static constexpr Crop listTitle{768,348,390,129},listRows{810,510,330,123};
    static constexpr Row steps[]={
        {"TRAINER_HUD",ap,en},{"TRAINER_PAUSE",ap,en},
        {"TRAINER_ENEMY_ROW",pauseTitle,pauseRows},{"TRAINER_OPEN_ENEMY",pauseTitle,pauseRows},
        {"TRAINER_OPEN_LIST",enemyTitle,enemyRows},{"TRAINER_PICK_ROW",listTitle,listRows},
        {"TRAINER_SET",listTitle,listRows},{"TRAINER_AI_ROW",enemyTitle,enemyRows},
        {"TRAINER_AI_OFF",enemyTitle,enemyRows},{"TRAINER_APPLY",enemyTitle,enemyRows},
        {"TRAINER_BACK",enemyTitle,enemyRows},{"TRAINER_RESUME",pauseTitle,pauseRows}
    };
    unsigned next{},lastImage{},lastFrame{};
    unsigned discardedImage{},discardedFrame{};
    uint64_t hash{};
    bool pending{};
    bool active()const{return next!=0;}
    bool done()const{return next==std::size(steps);}
    std::string_view stage()const{return done()?"TRAINER_DONE":steps[next].name;}
    bool newer(unsigned image,unsigned frame)const{
        return image>lastImage && frame>lastFrame && (!active() || image-lastImage>=2) &&
               (!discardedImage || (image>=discardedImage+2 && frame>discardedFrame));
    }
    // One discarded menu verification, never the first HUD pair or a key.
    // Preserve next and the committed ticket. The following image must be
    // consumed by CAPTURE before parse() can accept the same verb again.
    bool discardTimeout(unsigned image,unsigned frame,uint64_t age,uint64_t elapsed){
        if(!pending || next<2 || done() || discardedImage || !newer(image,frame) || image>limit-3 ||
           elapsed<250 || elapsed>=2000 || age<elapsed || age>=validMs)return false;
        discardedImage=image;discardedFrame=frame;
        hash=0;pending=false;
        return true;
    }
    bool parse(std::string_view text,unsigned image,unsigned frame,Command& cmd){
        if(pending || done() || !newer(image,frame)) return false;
        const auto& row=steps[next];
        if(!text.starts_with(row.name) || text.size()!=row.name.size()+17 ||
           text[row.name.size()]!=' ') return false;
        uint64_t h=0;
        for(char c:text.substr(row.name.size()+1)){
            if(c>='0' && c<='9') h=(h<<4)|uint64_t(c-'0');
            else if(c>='a' && c<='f') h=(h<<4)|uint64_t(c-'a'+10);
            else return false;
        }
        hash=h;pending=true;cmd={Key::None,row.a,row.b};
        return true;
    }
    static uint64_t signature(std::span<const uint8_t> a,std::span<const uint8_t> b){
        uint64_t h=14695981039346656037ull;
        for(auto pixels:{a,b}) for(auto v:pixels) h=(h^v)*1099511628211ull;
        return h;
    }
    bool approved(std::span<const uint8_t> a,std::span<const uint8_t> b)const{
        if(!pending || done()) return false;
        const auto& row=steps[next];
        if(a.size()!=3*row.a.w*row.a.h || b.size()!=3*row.b.w*row.b.h ||
           signature(a,b)!=hash) return false;
        if(next<2) return true;
        // Compare selected vs adjacent row away from glyphs, in addition
        // to Python's identification of the title and the actual labels.
        const bool pause=next==2 || next==3 || next==11;
        const bool list=next==5 || next==6;
        const unsigned x=pause?429u:list?834u:1044u;
        const unsigned y=pause?144u:list?534u:528u;
        auto brightness=[&](unsigned top){
            unsigned sum=0;
            for(unsigned i=top;i<top+24;++i) for(unsigned j=x;j<x+36;++j){
                auto k=3*((i-row.b.y)*row.b.w+j-row.b.x);
                sum+=b[k]+b[k+1]+b[k+2];
            }
            return int(sum/(24*36*3));
        };
        const int delta=brightness(y)-brightness(y+(pause?63u:51u));
        const bool first=next==2 || next==4 || next==6 || next==7;
        return (first?delta:-delta)>=(pause?60:28);
    }
    void commit(unsigned image,unsigned frame){
        lastImage=image;lastFrame=frame;pending=false;++next;
    }
};
struct Review {
    static constexpr unsigned limit=40;
    static constexpr uint64_t totalMs=280000,validMs=30000,settleMs=1200;
    static constexpr std::string_view confirmations[]{"AC_DESIGN","ASSEMBLY","CORE"};
    unsigned stage{};
    bool acTest{},operation{},leftUsed{};
    static constexpr Crop prompt{476,1024,136,32}; // RB : AC TEST at 1920 x 1080
    static bool matchesStart(std::string_view text,uint64_t ticket){
        if(text.ends_with('\n')) text.remove_suffix(1);
        if(text.ends_with('\r')) text.remove_suffix(1);
        if(!ticket || text.empty() || text.front()=='0') return false;
        uint64_t value{};
        auto end=text.data()+text.size();
        auto result=std::from_chars(text.data(),end,value);
        return result.ec==std::errc{} && result.ptr==end && value==ticket;
    }
    bool locked() const {return stage>=3;}
    std::string_view allowed() const {
        if(operation) return locked()?"LOCKED":stage==0?"OPERATION":stage==1?"AC_TEST":
                             leftUsed?"AC_TEST_CONFIRM":"AC_TEST_SELECT_YES";
        if(acTest && stage==2) return "AC_TEST";
        return locked()?"LOCKED":confirmations[stage];
    }
    // Approval consumes this stage even if a later device operation fails.
    // Recovery means checking a fresh run, never repeating Enter blindly.
    void commit(Key key){
        if(key==Key::SelectYes){leftUsed=true;return;}
        if(key>=Key::Design) ++stage;
    }
    // Only for the transition scheduled by a successfully submitted step.
    // Passive captures (including every following LOCKED observation) keep
    // settleMs. Do not use the persistent operationConfirmed flag as a timer.
    uint64_t settleAfterApproval(Key key) const {
        return acTest && operation && leftUsed && stage==3 && key==Key::TestDialog
            ? settleMs+600 : settleMs;
    }
    Command parse(std::string_view text,unsigned width,unsigned height) const {
        auto n=text.find(' ');
        if(n==std::string_view::npos) return {};
        auto verb=text.substr(0,n);
        if(operation && !acTest) return {};
        const bool vertical=operation && stage<2 && (verb=="UP" || verb=="DOWN");
        if(acTest && (locked() || (!vertical && verb!=allowed()) || width!=1920 || height!=1080)) return {};
        Key key=Key::None;
        if(verb=="UP") key=Key::Up;
        if(verb=="DOWN") key=Key::Down;
        if(!locked() && verb=="LEFT") key=Key::Left;
        if(!locked() && verb=="RIGHT") key=Key::Right;
        if(!locked() && verb==allowed()){
            if(operation) key=stage==0?Key::Operation:stage==1?Key::OperationTest:
                              leftUsed?Key::TestDialog:Key::SelectYes;
            else key=acTest && stage==2?Key::AcTest:Key(unsigned(Key::Design)+stage);
        }
        if(key==Key::None) return {};
        auto crop=[&](Crop& c){
            for(auto* v:{&c.x,&c.y,&c.w,&c.h}){
                if(n==std::string_view::npos) return false;
                text.remove_prefix(n+1);
                n=text.find(' ');
                auto part=text.substr(0,n);
                if(part.empty()) return false;
                auto end=part.data()+part.size();
                auto result=std::from_chars(part.data(),end,*v);
                if(result.ec!=std::errc{} || result.ptr!=end) return false;
            }
            return c.w>=80 && c.w<=640 && c.h>=16 && c.h<=144 &&
                   c.w<=width && c.h<=height && c.x<=width-c.w && c.y<=height-c.h;
        };
        Crop r{},option{};
        if(!crop(r)) return {};
        if(dialog(key)){
            // 1920x1080 OPERATION dialog: question, then right NO before
            // the single Left step, or left YES on a later approval.
            const unsigned cx=key==Key::SelectYes?1150u:770u;
            if(!crop(option) || r.x>875 || r.x+r.w<1045 || r.y>481 || r.y+r.h<525 ||
               r.x<640 || r.x+r.w>1280 || r.y<426 || r.y+r.h>560 || r.y+r.h>option.y ||
               option.x<cx-185 || option.x>cx-50 || option.x+option.w<cx+24 ||
               option.x+option.w>cx+185 || option.y<550 || option.y>570 ||
               option.y+option.h<608 || option.y+option.h>645) return {};
        }
        if(n!=std::string_view::npos) return {};
        // AC TEST uses only the initial highlighted right-arm row. Do not
        // accept a crop of unrelated content or enter a parts list.
        if(key==Key::AcTest && (r.x>103 || r.y>199 || r.x+r.w<373 || r.y+r.h<240 ||
           r.x<85 || r.y<187 || r.x+r.w>595 || r.y+r.h>247)) return {};
        // The operator reads the label on every newly numbered image.
        if(key==Key::Operation && (r.x>153 || r.y>529 || r.x+r.w<325 || r.y+r.h<547 ||
           r.x<86 || r.x+r.w>453 || r.y<502 || r.y+r.h>572)) return {};
        // Only the observed fourth row. Exclude MISSION, REPLAY and TRAINING.
        if(key==Key::OperationTest && (r.x<485 || r.x>546 || r.x+r.w<669 || r.x+r.w>845 ||
           r.y<314 || r.y>339 || r.y+r.h<356 || r.y+r.h>382)) return {};
        return {key,r,option};
    }
    // Reuse only the two previously reviewed confirm actions in GarageInspectStep.
    // Never pass a newly added enum value as an input code to the boot module.
    static unsigned stepCode(Key k){
        if(k==Key::SelectYes) return unsigned(Key::Left);
        if(k==Key::Operation) k=Key::Design;
        if(k==Key::OperationTest || k==Key::TestDialog) k=Key::Assembly;
        return k<=Key::Core?unsigned(k):0;
    }
};

// The human checks the question and option text. Also demand the light
// selected background just left of that label in the approved RGB image.
inline bool highlighted(Key key,Crop r,std::span<const uint8_t> rgb){
    const unsigned x=key==Key::SelectYes?1100u:720u;
    if(!dialog(key) || !r.w || r.w>640 || !r.h || r.h>144 || r.x>x || r.y>580 ||
       r.x+r.w<x+20 || r.y+r.h<608 || rgb.size()!=3*r.w*r.h) return false;
    unsigned lit=0;
    for(unsigned j=580;j<608;++j) for(unsigned i=x;i<x+20;++i){
        auto p=rgb.data()+3*((j-r.y)*r.w+i-r.x);
        lit+=p[0]+p[1]+p[2]>=345;
    }
    return lit>=20*28*9/10;
}

// Compare the menu, including highlighted glyphs, with the approved pixels.
// Reject blank, unreadable and changing regions. The small allowance is for
// temporal dithering and noise in AC6's translucent panel background.
enum class Pixels {RGBA,BGRA,RGB10};
inline bool matches(Crop r,std::span<const uint8_t> approved,std::span<const uint8_t> current,
                    unsigned pitch,Pixels format){
    if(!r.w || !r.h || r.w>640 || r.h>144 || pitch<r.w*4 ||
       approved.size()!=3*r.w*r.h || current.size()!=size_t(pitch)*r.h) return false;
    unsigned changed=0,ink=0,background=0;
    for(unsigned y=0;y<r.h;++y) for(unsigned x=0;x<r.w;++x){
        auto p=current.data()+size_t(y)*pitch+x*4;
        auto q=approved.data()+3*(y*r.w+x);
        unsigned diff=0;
        for(unsigned c=0;c<3;++c){
            unsigned value;
            if(format==Pixels::RGB10){
                uint32_t packed=p[0]|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);
                value=(packed>>(10*c+2))&255;
            }else value=p[format==Pixels::BGRA?2-c:c];
            diff+=value>q[c]?value-q[c]:q[c]-value;
        }
        changed+=diff>75;
        unsigned sum=q[0]+q[1]+q[2];
        ink+=sum>495;
        background+=sum<360;
    }
    unsigned total=r.w*r.h;
    return ink>=64 && background>=64 && changed*200<=total;
}

// The arena grid scrolls behind the HUD. Recheck the fixed AP/EN bar
// scanlines and their dark references with the same per-pixel tolerances
// as a menu row. The ticket hash still covers both full raw rectangles.
inline bool trainerHudMatch(Crop box,std::span<const uint8_t> rgb,std::span<const uint8_t> current,
                            unsigned pitch,Pixels format){
    const bool ap=box.x==Trainer::ap.x;
    const Crop expected=ap?Trainer::ap:Trainer::en;
    if(box.x!=expected.x || box.y!=expected.y || box.w!=expected.w || box.h!=expected.h ||
       pitch<4*box.w || rgb.size()!=3*box.w*box.h || current.size()!=size_t(pitch)*box.h) return false;
    std::array<uint8_t,4000*3> ref;
    std::array<uint8_t,4000*4> actual;
    unsigned n=0,blue=0,bar=0;
    auto rows=[&](unsigned x,unsigned y,unsigned w,unsigned h,bool fill){
        for(unsigned i=y;i<y+h;++i) for(unsigned j=x;j<x+w;++j){
            const auto* p=rgb.data()+3*((i-box.y)*box.w+j-box.x);
            const auto* q=current.data()+size_t(i-box.y)*pitch+4*(j-box.x);
            if(fill){
                int r=p[0],g=p[1],b=p[2];
                blue+=r>=105 && r<=202 && g-r>=8 && g-r<=50 && b-r>=16 && b-r<=78;
                ++bar;
            }
            for(unsigned c=0;c<3;++c) ref[3*n+c]=p[c];
            for(unsigned c=0;c<4;++c) actual[4*n+c]=q[c];
            ++n;
        }
    };
    if(ap){
        rows(180,841,270,2,false);
        rows(180,852,270,3,false);
        rows(180,893,270,6,true);
    }else{
        rows(718,916,80,1,false);
        rows(675,918,560,7,true);
    }
    const unsigned width=ap?270u:80u;
    return blue*10>=bar*9 && matches({0,0,width,n/width},{ref.data(),3*n},
                                    {actual.data(),4*n},4*width,format);
}
} // namespace ac6::inspect
