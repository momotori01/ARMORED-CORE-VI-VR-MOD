// Every control of the cabin that a finger works, with the forefinger straight and with it lying on its trigger (BACKLOG 237): the controller feels it there, the hand is
// seen with that finger bent, and it is the foremost point of what is seen that pushes. The real Cockpit::track(), no window, no game.
//   bent_finger_test [cockpit.ac6mesh]              what has to be so
//   bent_finger_test [cockpit.ac6mesh] table        every control and every way to hold the controller, in numbers
//   ... starter | grabs | one STAGE THING SIDE STANCE POSE | replay HANDS.TSV...
#define AC6_FLIGHT_ONLY
#include "cabin_sway.cpp"
#include "coop_squad_down.hpp"
#include "hand_replay.hpp"

namespace {
enum How {Push,Flick,Turn,Sweep,Thumb,ThumbFlick,ThumbTurn};
struct Thing {const char* name;Vec at,push;How how=Push;int id{};int group{};};
enum Kind : int {IdSwitch=0,IdStarter=8,IdPurge=10,IdPad=20,IdPanel=30,IdDetach=40,IdTag,IdAccess,IdAuto,IdRepair,IdAlly,IdTrace=50,IdCom=60,IdVol,IdMaster,IdMute,IdWheel,IdDisplay};
enum Stage {Cold,Ready,Flying,CutOff,Down,Tracing,Loose,Stages};
constexpr const char* stageName[Stages]{"起動前","起動待ち","出撃中","REBOOT の後","ダウン中","ARM TRACE 中","操縦桿の取り外し中"};

// How a hand is held at them: forward and up of the hand against the cabin, of the headset runs of 12-25 to 12-27 (the 364 pushes in them, the most different of each group).
// In them the left hand works what is on the left and the right one what is on the right. The other hand: the same seen in a mirror.
struct Held {int group;Vec forward,up;};
enum Group {Tabs,Keys,Batt,Start,Left,Right,Pad,Desk,Trace,Radio,Purge,Groups};
constexpr Held helds[]{
    {Tabs,{-.49f,-.61f,.62f},{.75f,.06f,.65f}},{Tabs,{-.39f,-.39f,.83f},{.90f,.01f,.43f}},{Tabs,{-.46f,-.63f,.63f},{.88f,-.22f,.42f}},{Tabs,{-.45f,-.77f,.46f},{.66f,.05f,.75f}},
    {Keys,{-.28f,-.62f,.73f},{.94f,-.02f,.35f}},{Keys,{-.36f,-.57f,.74f},{.92f,-.34f,.18f}},{Keys,{-.31f,-.80f,.52f},{.88f,-.03f,.48f}},{Keys,{-.25f,-.69f,.68f},{.86f,.16f,.48f}},
    {Batt,{.05f,-.98f,.20f},{.98f,.08f,.18f}},{Batt,{-.71f,-.65f,.26f},{-.63f,.76f,.18f}},{Batt,{.12f,-.99f,.01f},{.97f,.12f,-.23f}},{Batt,{-.26f,-.89f,.37f},{.96f,-.18f,.23f}},
    {Start,{-.42f,-.40f,.81f},{.30f,.78f,.54f}},{Start,{-.31f,-.31f,.90f},{.95f,-.02f,.32f}},{Start,{-.44f,-.51f,.74f},{-.43f,.84f,.32f}},{Start,{-.36f,-.50f,.79f},{-.06f,.86f,.51f}},{Start,{-.46f,-.46f,.76f},{.09f,.82f,.56f}},
    {Left,{-.45f,-.46f,.77f},{.53f,.55f,.64f}},{Left,{-.35f,-.60f,.72f},{.91f,-.03f,.42f}},{Left,{-.71f,-.40f,.58f},{.04f,.80f,.60f}},{Left,{-.24f,-.50f,.83f},{.75f,.45f,.49f}},
    {Right,{-.31f,-.33f,.89f},{.93f,.11f,.36f}},{Right,{-.29f,-.30f,.91f},{.67f,.61f,.42f}},{Right,{-.24f,-.47f,.85f},{.82f,.37f,.44f}},{Right,{-.45f,-.23f,.86f},{.82f,.28f,.50f}},
    {Pad,{-.31f,-.37f,.88f},{.92f,.11f,.37f}},{Pad,{-.13f,-.66f,.74f},{.98f,-.17f,.02f}},{Pad,{-.13f,-.27f,.95f},{.77f,.57f,.27f}},{Pad,{-.54f,-.27f,.80f},{.75f,.27f,.60f}},
    {Desk,{.52f,-.58f,.63f},{.77f,0,-.64f}},{Desk,{.49f,-.68f,.55f},{.67f,-.12f,-.74f}},{Desk,{.05f,-.98f,.20f},{.98f,.08f,.18f}},{Desk,{.12f,-.99f,.01f},{.97f,.12f,-.23f}},
    {Trace,{-.26f,-.43f,.87f},{.94f,-.33f,.12f}},{Trace,{-.25f,-.70f,.67f},{.94f,0,.35f}},{Trace,{-.21f,-.57f,.80f},{.98f,-.10f,.18f}},{Trace,{-.17f,-.24f,.96f},{.95f,-.29f,.10f}},
    {Radio,{-.50f,-.36f,.79f},{.63f,.48f,.62f}},{Radio,{-.63f,-.46f,.62f},{.76f,-.18f,.63f}},{Radio,{-.19f,-.52f,.83f},{.93f,-.37f,-.02f}},{Radio,{-.59f,-.37f,.72f},{.80f,-.12f,.59f}},
    {Purge,{-.49f,-.61f,.62f},{.75f,.06f,.65f}},{Purge,{-.39f,-.39f,.83f},{.90f,.01f,.43f}},{Purge,{-.45f,-.77f,.46f},{.66f,.05f,.75f}},{Purge,{-.45f,-.46f,.77f},{.53f,.55f,.64f}},
};
std::vector<Thing> things(Stage stage){
    std::vector<Thing> t;
    const Vec in=scale(VoicePanel::out,-1);
    constexpr const char* names[]{"LEFT","PILOT","RIGHT","ARM","RDY","BATT 左","BATT 中","BATT 右"};
    if(stage==Cold) for(int k=0;k<Ignition::switches;++k) t.push_back({names[k],Ignition::buttons[k],Ignition::push[k],Push,IdSwitch+k,k<3?Tabs:k<5?Keys:Batt});
    if(stage==Ready || stage==CutOff || stage==Down) t.push_back({"イグニッション",Ignition::buttons[Ignition::Starter],Ignition::push[Ignition::Starter],Push,IdStarter,Start});
    const bool flies=stage==Flying || stage==Tracing || stage==Loose;
    if(flies){
        constexpr const char* pad[]{"3x3 の 1","3x3 の 2","3x3 の 3","3x3 の 4","3x3 の 5","3x3 の 6","3x3 の 7","3x3 の 8","3x3 の 9"};
        for(int k=0;k<9;++k) t.push_back({pad[k],OptionPad::face(k),OptionPad::push,Push,IdPad+k,Pad});
        t.push_back({"SYSTEM",PanelButtons::face(PanelButtons::System),PanelButtons::push,Push,IdPanel+PanelButtons::System,Left});
        t.push_back({"REBOOT",PanelButtons::face(PanelButtons::Reboot),PanelButtons::push,Push,IdPanel+PanelButtons::Reboot,Left});
        t.push_back({"LEVER DETACH",AuxSwitches::keyFace[AuxSwitches::Detach],AuxSwitches::keyPush[AuxSwitches::Detach],Push,IdDetach,Right});
        t.push_back({"ALLY TAG",AuxSwitches::keyFace[AuxSwitches::Tag],AuxSwitches::keyPush[AuxSwitches::Tag],Push,IdTag,Right});
        t.push_back({"ACCESS",AuxSwitches::keyFace[AuxSwitches::DeskAccess],AuxSwitches::keyPush[AuxSwitches::DeskAccess],Push,IdAccess,Desk});
        t.push_back({"AUTO SCAN",AuxSwitches::keyFace[AuxSwitches::Auto],AuxSwitches::keyPush[AuxSwitches::Auto],Push,IdAuto,Desk});
        t.push_back({"REPAIR KIT",AuxSwitches::keyFace[AuxSwitches::Repair],AuxSwitches::keyPush[AuxSwitches::Repair],Push,IdRepair,Desk});
        t.push_back({"IFF OVERRIDE",AllyButton::face,AllyButton::push,Push,IdAlly,Right});
        t.push_back({"ARM TRACE 左",armtrace::Panel{}.tip(0),in,Push,IdTrace,Trace});
        t.push_back({"ARM TRACE 右",armtrace::Panel{}.tip(1),in,Push,IdTrace+1,Trace});
        t.push_back({"ARM TRACE の輪",armtrace::TraceDial::top(),in,Sweep,IdWheel,Trace});
        constexpr const char* purge[]{"PURGE 左腕","PURGE 右腕","PURGE 左肩","PURGE 右肩"};
        if(stage!=Tracing) for(int k=0;k<4;++k) t.push_back({purge[k],AuxSwitches::buttons[AuxSwitches::LeftArm+k],AuxSwitches::push[AuxSwitches::LeftArm+k],Push,IdPurge+k,Purge});
    }
    t.push_back({"MUTE",PanelButtons::face(PanelButtons::Mute),PanelButtons::push,Push,IdMute,Left});
    t.push_back({"COM",VoicePanel::socket,in,Flick,IdCom,Radio});
    t.push_back({"VOL",VoicePanel::knob,in,Turn,IdVol,Radio});
    t.push_back({"主音量レバー",MasterLever::socket,in,Flick,IdMaster,Radio});
    // The button DISPLAY below the centre display, as it stands out and pushed in.
    t.push_back({"DISPLAY",DisplaySwitch::face(DisplaySwitch::high),DisplaySwitch::push,Push,IdDisplay,Left});
    t.push_back({"DISPLAY 戻す",DisplaySwitch::face(DisplaySwitch::low),DisplaySwitch::push,Push,IdDisplay,Left});
    if(stage>=Tracing) return t;
    // What the thumb of a closed hand works as well.
    t.push_back({"COM 親指",VoicePanel::socket,in,ThumbFlick,IdCom,Radio});
    t.push_back({"VOL 親指",VoicePanel::knob,in,ThumbTurn,IdVol,Radio});
    t.push_back({"主音量 親指",MasterLever::socket,in,ThumbFlick,IdMaster,Radio});
    t.push_back({"DISPLAY 親指",DisplaySwitch::face(DisplaySwitch::high),DisplaySwitch::push,Thumb,IdDisplay,Left});
    if(stage==Flying){
        constexpr const char* purge[]{"PURGE 左腕 親指","PURGE 右腕 親指","PURGE 左肩 親指","PURGE 右肩 親指"};
        for(int k=0;k<4;++k) t.push_back({purge[k],AuxSwitches::buttons[AuxSwitches::LeftArm+k],AuxSwitches::push[AuxSwitches::LeftArm+k],Thumb,IdPurge+k,Purge});
    }
    return t;
}
// What a finger has done, one id for each, in one update.
struct Seen {
    unsigned trace;float volume;bool com,mute;int master;
    explicit Seen(const Cockpit& c):trace(c.armPanel.mask()),volume(c.voice.volume),com(c.voice.enabled),mute(c.voice.mute),master(c.master.place){}
    void see(const Cockpit& c,int side,std::vector<int>& got){
        if(c.ignition.worked[side]>=0) got.push_back(IdSwitch+c.ignition.worked[side]);
        if(c.aux.pulse>=AuxSwitches::LeftArm && c.aux.pulse<AuxSwitches::Count) got.push_back(IdPurge+c.aux.pulse-AuxSwitches::LeftArm);
        if(c.aux.detachHand>=0) got.push_back(IdDetach);
        if(c.aux.tagHand>=0) got.push_back(IdTag);
        if(c.aux.pulse==AuxSwitches::Scan) got.push_back(IdAccess);
        if(c.aux.autoHand>=0) got.push_back(IdAuto);
        if(c.aux.repairHand>=0) got.push_back(IdRepair);
        if(c.ally.by>=0) got.push_back(IdAlly);
        if(c.displaySwitch.by>=0) got.push_back(IdDisplay);
        if(c.optionPad.by>=0) got.push_back(IdPad+std::max(0,c.optionPad.pressed));
        for(int k:{PanelButtons::System,PanelButtons::Reboot}) if(c.panelButtons.by[k]>=0) got.push_back(IdPanel+k);
        const Seen now(c);
        if(const unsigned by=now.trace^trace) got.push_back(by==armtrace::both?IdWheel:IdTrace+(by&armtrace::left?0:1));
        if(now.com!=com) got.push_back(IdCom);
        if(now.mute!=mute) got.push_back(IdMute);
        if(now.master!=master) got.push_back(IdMaster);
        if(now.volume!=volume && (got.empty() || got.back()!=IdVol)) got.push_back(IdVol);
        *this=now;
    }
};
struct Stance {
    const char* name;
    int touch;              // 1 on the trigger, 0 off it, 2: felt on and off
    float trigger;
    float fingers;          // the other three closed round the controller
    bool index;             // a controller that measures the force (Index), or one that knows open and shut (Touch)
    float force=0;          // on the grip of an Index
};
constexpr Stance stances[]{
    {"伸ばす",0,0,1,true},{"触れる 0",1,0,1,true},{"触れる 3 指開き",1,0,0,true},{"引き .10",1,.10f,1,true},{"引き .15",1,.15f,1,true},{"引き .20",1,.20f,1,true},{"引き .30",1,.30f,1,true},
    {"引き .60",1,.60f,1,true},{"ちらつき",2,0,1,true},{"ちらつき 引き .15",2,.15f,1,true},{"握り込み 伸ばす",0,0,1,true,.30f},{"握り込み 触れる",1,0,1,true,.30f},{"Touch 伸ばす",0,0,1,false},{"Touch 触れる",1,0,1,false},{"Touch 引き .20",1,.20f,1,false},
};
// The turn that a controller is held with so that the hand of the cabin points along `forward`, the back of it to `up`.
Rot held(int side,const char* profile,Vec forward,Vec up){
    HandInput in{};
    in.hold=handhold::of(profile,side);
    in.tracked=in.oriented=true;
    XrPosef none{{0,0,0,1},{0,0,0}};
    GlovePose g;
    g.update(in,none);
    const auto flip=[](Vec v){return Vec{v.x,v.y,-v.z};};
    const auto unit=[](Vec v){return scale(v,1/std::sqrt(dot(v,v)));};
    const auto frame=[&](Vec f,Vec u,Vec (&m)[3]){m[0]=unit(flip(f));u=flip(u);m[1]=unit(minus(u,scale(m[0],dot(u,m[0]))));m[2]=cross(m[0],m[1]);};
    Vec from[3],to[3];
    frame(g.basis.forward,g.basis.up,from);frame(forward,up,to);
    float r[3][3]{};
    for(int k=0;k<3;++k){
        const float a[3]{to[k].x,to[k].y,to[k].z},b[3]{from[k].x,from[k].y,from[k].z};
        for(int i=0;i<3;++i) for(int j=0;j<3;++j) r[i][j]+=a[i]*b[j];
    }
    Rot q{};
    const float t=r[0][0]+r[1][1]+r[2][2];
    if(t>0){const float s=std::sqrt(t+1)*2;q={(r[2][1]-r[1][2])/s,(r[0][2]-r[2][0])/s,(r[1][0]-r[0][1])/s,s/4};}
    else if(r[0][0]>r[1][1] && r[0][0]>r[2][2]){const float s=std::sqrt(1+r[0][0]-r[1][1]-r[2][2])*2;q={s/4,(r[0][1]+r[1][0])/s,(r[0][2]+r[2][0])/s,(r[2][1]-r[1][2])/s};}
    else if(r[1][1]>r[2][2]){const float s=std::sqrt(1+r[1][1]-r[0][0]-r[2][2])*2;q={(r[0][1]+r[1][0])/s,s/4,(r[1][2]+r[2][1])/s,(r[0][2]-r[2][0])/s};}
    else{const float s=std::sqrt(1+r[2][2]-r[0][0]-r[1][1])*2;q={(r[0][2]+r[2][0])/s,(r[1][2]+r[2][1])/s,s/4,(r[1][0]-r[0][1])/s};}
    return q;
}
constexpr const char* indexProfile="/interaction_profiles/valve/index_controller";
constexpr const char* touchProfile="/interaction_profiles/oculus/touch_controller";
// How far the finger of that hand is bent as it is seen: FingerPoint::update.
float seenIndex(float trigger,int touch){
    const float own=.15f+.85f*std::clamp((trigger-.05f)/.76f,0.f,1.f);
    return touch?FingerPoint::relaxed+(1-FingerPoint::relaxed)*std::clamp((own-FingerPoint::straight)/(1-FingerPoint::straight),0.f,1.f):own;
}
// The controller so that the finger that is seen ends at `p`.
HandInput put(const Flight& f,int side,Vec p,Rot turn,const Stance& s,float index,bool touched,bool thumb=false){
    const XrPosef seen=Pair::shifted(f.pair.panel,f.cabin.seat.position);
    HandInput in{};
    in.hold=handhold::of(s.index?indexProfile:touchProfile,side);
    in.force=s.index;
    in.tracked=in.oriented=true;
    in.position=seen.position;
    in.rotation=after(seen.orientation,turn);
    in.fingers=s.fingers;
    // A closed hand of a controller that knows only open and shut has its grip pressed; one that measures the force has none on it.
    in.pressure=s.index?s.force:s.fingers;
    in.trigger=s.trigger;
    in.thumb=1;
    in.touch=touched;
    GlovePose g;
    g.update(in,seen);
    for(int k=0;k<2;++k){
        g.index=index;
        Vec to=p;
        if(f.cabin.detach.out(side)){GlovePose round=g;round.grip=2;to=minus(p,FingerPoint::further(round,side,index<.5f?1.f:0.f,f.cabin.fingerPoint.gloves));}
        const Vec d=minus(to,k?thumb?AuxSwitches::thumbtip(g,side):Ignition::fingertip(g,side):in.inSeat(seen));
        in.position=plus(in.position,rotate(seen.orientation,{d.x,d.y,-d.z}));
        g.update(in,seen);
    }
    return in;
}
// REBOOT is there only where the display can be drawn. This one is never asked for anything.
struct Pipeline final : ID3D12PipelineState {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID,void** to) override {*to=nullptr;return E_NOINTERFACE;}
    ULONG STDMETHODCALLTYPE AddRef() override {return 2;}
    ULONG STDMETHODCALLTYPE Release() override {return 1;}
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID,UINT*,void*) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID,UINT,const void*) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID,const IUnknown*) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID,void**) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetCachedBlob(ID3DBlob**) override {return E_NOTIMPL;}
};
struct Result {int right{},wrong{};std::vector<int> got;bool took{};float least{1},index{},deep{-1};bool points{true},hidden{};};
// Where the fingertip goes for one thing: from 9 cm in front of it, to 14 mm behind its face, and back.
std::vector<Vec> strokes(const Cockpit& c,const Thing& t,Vec slant){
    std::vector<Vec> to;
    const Vec up=VoicePanel::up,out=scale(t.push,-1);
    const auto step=[&](Vec p){to.push_back(p);};
    if(t.how==Push || t.how==Thumb){
        const Vec way=plus(t.push,slant);
        for(int n=0;n<82;++n) step(plus(t.at,scale(way,-.090f+std::max(0,n-24)*.0018f)));       // 16 cm a second, as they came in those runs
        for(int n=0;n<30;++n) step(plus(t.at,scale(way,.0144f-n*.0035f)));
    }else if(t.how==Flick || t.how==ThumbFlick){
        // From below its end to above it, or the other way, as it stands.
        const bool com=t.id==IdCom;
        const float sign=com?(c.voice.enabled?-1.f:1.f):(c.master.place<1?1.f:-1.f),depth=com?.028f:.022f;
        const auto at=[&](float y,float z){return plus(t.at,plus(scale(up,y*sign),scale(out,z)));};
        for(int n=0;n<24;++n) step(at(-.045f,.09f));
        for(int n=0;n<20;++n) step(at(-.045f,.09f-(.09f-depth)*(n+1)/20));
        for(int n=0;n<28;++n) step(at(-.045f+n*.0027f,depth));
        for(int n=0;n<20;++n) step(at(.030f,depth+n*.004f));
    }else if(t.how==Turn || t.how==ThumbTurn){
        const float to=c.voice.volume>.5f?1.f:-1.f;       // to the left makes it less
        const auto at=[&](float a,float z){return plus(t.at,plus(plus(Vec{.013f*std::sin(a),0,0},scale(up,.013f*std::cos(a))),scale(out,z)));};
        for(int n=0;n<44;++n) step(at(0,.090f-std::max(0,n-24)*.0043f));
        for(int n=0;n<60;++n) step(at(-to*n*.12f,.004f));
        for(int n=0;n<20;++n) step(at(0,.010f+n*.004f));
    }else{
        const auto at=[&](float y,float z){return plus(t.at,plus(scale(up,c.armPanel.mask()?y:-y),scale(out,z)));};      // down it puts both on
        for(int n=0;n<24;++n) step(at(-.030f,.09f));
        for(int n=0;n<20;++n) step(at(-.030f,.09f-.088f*(n+1)/20));
        for(int n=0;n<26;++n) step(at(-.030f+n*.0024f,.002f));
        for(int n=0;n<20;++n) step(at(.030f,.004f+n*.004f));
    }
    return to;
}
template<class C> void asSeen(C& c,RestartHands& hands){
    if constexpr(requires{c.asSeen(hands);}) c.asSeen(hands);
    else for(int i=0;i<2;++i) hands.hands[i].basis.position=plus(hands.hands[i].basis.position,c.heldOff[i]);
}
// One hand works one thing.
Result work(Stage stage,Thing t,int side,const Held& how,const Stance& s,Vec slant,bool print=false){
    viewchoice::choose(viewchoice::SeeThrough,t.id==IdDisplay && t.at.z==DisplaySwitch::face(DisplaySwitch::low).z);     // pushed in already
    static Pipeline drawn;
    Flight f;
    Display::exposed(f.cabin,&drawn);
    if(stage==Cold || stage==Ready){
        Display::begin(f.cabin);
        if(stage==Ready) f.cabin.ignition.raise();
    }else if(stage==CutOff){
        const HandInput none[2]{};
        f.cabin.cutPower();
        for(int n=0;n<1400 && !f.cabin.cut.ready();++n) f.picture(none,{0,0,0,1});
        f.picture(none,{0,0,0,1});
        CHECK(f.cabin.starting() && f.cabin.ignition.startEnabled && f.cabin.ignition.ready());
    }
    coopdown::SeatRestart restart;
    if(stage==Down){
        const HandInput none[2]{};
        f.cabin.liveDamage=2;f.cabin.inputPaused=true;
        for(int n=0;n<1100;++n) f.picture(none,{0,0,0,1});
        CHECK(f.cabin.emergency.phase==EmergencyCamera::Phase::Camera && f.cabin.ignition.ready());
    }
    if(stage==Tracing){
        // Put on by the wheel, with a straight finger.
        const Thing wheel{"",armtrace::TraceDial::top(),scale(VoicePanel::out,-1),Sweep,IdWheel,Trace};
        const Rot turn=held(1,indexProfile,{.26f,-.43f,.87f},{-.94f,-.33f,.12f});
        for(const Vec p:strokes(f.cabin,wheel,{})){HandInput hands[2]{};hands[1]=put(f,1,p,turn,stances[0],.15f,false);f.picture(hands,{0,0,0,1});}
        const HandInput none[2]{};
        for(int n=0;n<30;++n) f.picture(none,{0,0,0,1});
        CHECK(f.cabin.armPanel.mask()==armtrace::both);
        if(t.id==IdTrace || t.id==IdTrace+1) t.at=f.cabin.armPanel.tip(unsigned(t.id-IdTrace));
    }
    if(stage==Loose){
        // LEVER DETACH on, both hands take their sticks: these come off.
        f.cabin.detach.want=true;
        for(int n=0;n<40;++n){
            HandInput hands[2]{};
            for(int i=0;i<2;++i){
                hands[i]=f.at(i,grips[i],{0,0,0,1},{0,0,0,1});
                const Vec d=minus(grips[i],hands[i].inSeat(f.pair.cabin()));
                hands[i].position=plus(hands[i].position,rotate(f.pair.cabin().orientation,{d.x,d.y,-d.z}));
                hands[i].pressure=n>10?.6f:0.f;hands[i].force=true;hands[i].fingers=n>10?1.f:0.f;hands[i].touch=1;
            }
            f.picture(hands,{0,0,0,1});
        }
        CHECK(f.cabin.detach.out(0) && f.cabin.detach.out(1));
    }
    const Rot turn=held(side,s.index?indexProfile:touchProfile,side?Vec{-how.forward.x,how.forward.y,how.forward.z}:how.forward,side?Vec{-how.up.x,how.up.y,how.up.z}:how.up);
    const float index=stage==Tracing?.15f+.85f*std::clamp((s.trigger-.05f)/.76f,0.f,1.f):stage==Loose && s.touch?.691f:seenIndex(s.trigger,s.touch);     // an arm that is followed has its finger as the trigger has it
    const Vec up=t.how==Push || t.how==Thumb?Vec{0,t.push.z,-t.push.y}:VoicePanel::up,out=scale(t.push,-1);
    Seen watch(f.cabin);
    Result r;
    r.index=index;
    HandInput hands[2]{};
    Dice d{std::mt19937(237+unsigned(t.id)*7+unsigned(side)+unsigned(1000*slant.x)+unsigned(500*how.forward.x+500))};
    // The flicker of the sensor as it was felt on 12-31 at 00:17, the hand at the left panel: milliseconds on the trigger, off it, and so on.
    constexpr int flicker[]{93,161,40,40,534,414,13,173,53,94,13,13,695,120,13,13,53,27,13,14,26,147,67,41,26,80,40,159,67,67,14,13,13,132,40,14,26,27,13,40,40,80,27,107,13,133,14,13,40,13,14,2240,14,973,14};
    size_t phase=size_t(d.in(0,17))*2;float left=float(flicker[phase]);bool touched=s.touch!=0;
    float aim=index;            // who sees the finger bent brings its tip to the button, and is a quarter of a second behind
    const bool thumb=t.how>=Thumb;
    const auto step=[&](Vec p){
        if(s.touch==2 && (left-=11.1f)<=0){touched=!touched;phase=(phase+1)%std::size(flicker);left+=float(flicker[phase]);}
        if(stage!=Loose) aim+=(r.index-aim)*(1-std::exp(-.0111f/.25f));      // there the finger goes out by itself before a switch, and the hand knows where to
        hands[side]=put(f,side,p,turn,s,aim,touched,thumb);
        f.picture(hands,{0,0,0,1});
        watch.see(f.cabin,side,r.got);
        if(stage==Down){
            RestartHands key;
            key.when=f.pair.time;key.lobby=key.session=key.sortie=key.pilot=key.lease=key.shutdown=1;
            auto pair=RestartHands::capture(key,f.pair.cabin(),hands);
            if(pair){pair->switches=f.cabin.ignition.ready();asSeen(f.cabin,*pair);}
            if(restart.step(pair,1,true).pressed) r.got.push_back(IdStarter);
        }
        r.took|=f.cabin.levers.side[side].latched || f.cabin.gripPick.pitch==side || f.cabin.deckPick.hand==side || f.cabin.seat.owner==side || f.cabin.eject.owner==side;
        const auto& g=Display::shown(f.cabin,side);
        r.index=g.index;
        r.hidden|=!g.visible || g.actuator[3]!=0;
        const Vec tip=Ignition::fingertip(g,side),off=minus(tip,t.at);
        const float z=dot(off,t.push);
        r.deep=std::max(r.deep,z);
        if(z>-.02f) r.points&=bool(Ignition::point(g,side));
        if(print && thumb){
            const Vec at_=minus(AuxSwitches::thumbtip(g,side),t.at);
            std::printf("    親指 横 %.1f 上 %.1f 手前 %.1f mm  指 %.3f 押さえ %.1f %.1f %.1f  %s%s\n",double(1000*at_.x),double(1000*dot(at_,up)),double(1000*dot(at_,out)),double(g.index),
                        double(1000*f.cabin.heldOff[side].x),double(1000*f.cabin.heldOff[side].y),double(1000*f.cabin.heldOff[side].z),Ignition::point(g,side)?"指さし":"",r.got.empty()?"":" 動いた");
        }else if(print) std::printf("    狙い %.1f mm  見える先 横 %.1f 上 %.1f 奥 %.1f mm  指 %.3f  %s\n",double(1000*dot(minus(p,t.at),t.push)),double(1000*off.x),double(1000*dot(off,up)),double(1000*z),double(g.index),
                              f.cabin.ignition.worked[side]>=0?"押した":f.cabin.levers.side[side].latched?"操縦桿を握った":Ignition::point(g,side)?"":"指さしと見ない");
    };
    for(const Vec p:strokes(f.cabin,t,slant)) step(p);
    if(t.id==IdPanel+PanelButtons::Reboot) std::erase(r.got,int(IdWheel));      // with the power goes ARM TRACE
    for(int id:r.got) (id==t.id?r.right:r.wrong)++;
    return r;
}
const char* idName(int id){
    for(const Stage s:{Cold,Ready,Flying}) for(const auto& t:things(s)) if(t.id==id) return t.name;
    return id==IdPanel+PanelButtons::Reboot?"REBOOT":"?";
}
void starterNumbers(){
    const auto t=things(Ready).front();
    for(const Stance& s:stances){
        const Held& how=helds[15];
        std::printf("イグニッション 右手 %s: 指 %.3f\n",s.name,double(seenIndex(s.trigger,s.touch)));
        const auto r=work(Ready,t,1,how,s,{},true);
        std::printf("  -> %s\n",r.right==1 && !r.wrong?"押せる":r.took?"レバーに取られた":!r.points?"指さしと見ない":"押せない");
    }
}
// What a hand takes hold of when it closes, with its finger off the trigger and on it: the levers lie among the switches, and the nearest counts.
// (The levers under the seat and of the ejection ask for no finger at all: SeatHome, CabinEject.)
void grabs(bool print){
    struct Bar {const char* name;int side,id;};
    enum {Stick,Lock,Deck};
    constexpr Bar bars[]{{"操縦桿 左",0,Stick},{"操縦桿 右",1,Stick},{"PITCH LOCK",1,Lock},{"操作盤のレバー",0,Deck}};
    constexpr Stance ways[]{{"伸ばす",0,0,1,true},{"触れる",1,0,1,true},{"触れる 引き .20",1,.20f,1,true},{"触れる 引き .30",1,.30f,1,true}};
    for(const Bar& b:bars){
        int took[4]{},other[4]{},all=0,lost[4]{};
        for(size_t k=0;k<std::size(helds);k+=3) for(const Vec off:{Vec{},Vec{.04f,0,0},Vec{-.04f,0,0},Vec{0,.04f,0},Vec{0,-.04f,0},Vec{0,0,.04f},Vec{0,0,-.04f}}){
            ++all;
            int first=-1;
            for(int w=0;w<4;++w){
                Flight f;
                auto& c=f.cabin;
                CHECK(c.gripPick.live && c.deckPick.live);
                const Vec forward=helds[k].forward,up=helds[k].up;
                const Rot turn=held(b.side,indexProfile,b.side?Vec{-forward.x,forward.y,forward.z}:forward,b.side?Vec{-up.x,up.y,up.z}:up);
                HandInput h=put(f,b.side,{},turn,ways[w],seenIndex(ways[w].trigger,ways[w].touch),ways[w].touch!=0);
                const XrPosef seen=Pair::shifted(f.pair.panel,c.seat.position);
                GlovePose g;g.update(h,seen);
                const Vec to=plus(off,b.id==Stick?grips[b.side]:b.id==Lock?PitchGrip::middle(c.pitchLever.angle()):c.deckPick.tip());
                const Vec d=minus(to,b.id<Lock?h.inSeat(seen):PitchGrip::between(g,b.side));
                h.position=plus(h.position,rotate(seen.orientation,{d.x,d.y,-d.z}));
                HandInput hands[2]{};
                for(int n=0;n<30;++n){hands[b.side]=h;hands[b.side].pressure=n<20?0.f:.6f;f.picture(hands,{0,0,0,1});}
                const int has=c.levers.side[b.side].latched?Stick:c.gripPick.pitch==b.side?Lock:c.deckPick.hand==b.side?Deck:9;
                took[w]+=has==b.id;other[w]+=has!=b.id && has!=9;
                if(w==0) first=has;
                lost[w]+=first==b.id && has!=b.id;
            }
        }
        for(int w=0;w<4;++w){
            if(print) std::printf("握る %s | %s | %d/%d 別の物 %d | 伸ばせば握れて、これでは握れない %d\n",b.name,ways[w].name,took[w],all,other[w],lost[w]);
            // Never something else. Beside a switch the hand of a bent finger is further from it, and has the lever more often.
            CHECK(other[w]==0 && took[w]>=took[0] && (b.id!=Stick || took[w]==all) && took[w]==(b.id==Stick?105:b.id==Lock?(w?57:40):w?96:91) && lost[w]==(w && b.id!=Stick?b.id==Lock?2:1:0));
        }
    }
}
// LEVER POSITION SETTING, just below DISPLAY: a hand comes to it, closes, pushes it over and pulls it back, opens and goes. DISPLAY stays as it was, however the hand lies.
void besideDisplay(bool print){
    constexpr Stance ways[]{{"伸ばす",0,0,1,true},{"触れる",1,0,1,true},{"触れる 引き .30",1,.30f,1,true}};
    int all=0,took=0,thrown=0;
    for(int side:{0,1}) for(size_t k=0;k<std::size(helds);k+=2) for(const Stance& w:ways) for(const Vec off:{Vec{},Vec{.03f,0,0},Vec{-.03f,0,0},Vec{0,.03f,0},Vec{0,-.03f,0},Vec{0,0,.03f}}){
        Flight f;
        auto& c=f.cabin;
        const Vec forward=helds[k].forward,up=helds[k].up;
        const Rot turn=held(side,indexProfile,side?Vec{-forward.x,forward.y,forward.z}:forward,side?Vec{-up.x,up.y,up.z}:up);
        bool had=false,went=false;
        const auto step=[&](Vec to,float grip){
            HandInput h=put(f,side,{},turn,w,seenIndex(w.trigger,w.touch),w.touch!=0);
            const XrPosef seen=Pair::shifted(f.pair.panel,c.seat.position);
            GlovePose g;g.update(h,seen);
            const Vec d=minus(to,PitchGrip::between(g,side));
            h.position=plus(h.position,rotate(seen.orientation,{d.x,d.y,-d.z}));
            h.pressure=grip;
            HandInput hands[2]{};hands[side]=h;
            f.picture(hands,{0,0,0,1});
            had|=c.deckPick.hand==side;
            went|=c.displaySwitch.by>=0;
        };
        const Vec at=plus(c.deckPick.tip(),off),from=plus(at,{side?.10f:-.10f,.14f,-.20f});
        const auto go=[&](Vec a,Vec b,int n,float grip){for(int i=1;i<=n;++i) step(plus(a,scale(minus(b,a),float(i)/n)),grip);};
        go(from,at,40,0);go(at,at,6,.6f);
        go(at,plus(at,{0,-.01f,.11f}),30,.6f);go(plus(at,{0,-.01f,.11f}),at,30,.6f);
        go(at,at,6,0);go(at,from,40,0);
        ++all;took+=had;thrown+=went;
    }
    if(print || thrown) std::printf("操作盤のレバーを使う手 %d 通り、握れた %d、DISPLAY が替わった %d\n",all,took,thrown);
    CHECK(!thrown && took>all/2);
}
// The whole table: returns how many of the ways of every stance work.
int table(bool print){
    int bad=0;
    // The way they are known to fail, of 4: the thumb of the right hand goes on to VOL below SYSTEM, and the finger before it through that. And a hand of a Touch that comes to
    // the wheel from 1 cm above it.
    const auto known=[](Stage stage,const Thing& t,int side,const Stance& s){
        if(t.id==IdVol && t.how==ThumbTurn && side==1 && (stage==Flying || stage==CutOff)) return 1;
        return int(t.id==IdWheel && stage==Flying && !s.index);
    };
    for(const Stage stage:{Cold,Ready,Flying,CutOff,Down,Tracing,Loose}){
        if(print){std::printf("\n%s\n%-22s",stageName[stage],"");for(const auto& s:stances) std::printf(" | %s",s.name);std::printf("\n");}
        for(const auto& t:things(stage)) for(int side:{0,1}){
            if(print) std::printf("%s %s",t.name,side?"右":"左");
            std::map<std::string,int> why;
            for(const auto& s:stances){
                // What is no other case is not looked at each time.
                const std::string_view way=s.name;
                if(!print && way!="伸ばす" && way!="触れる 0" && way!="引き .20" && way!="引き .60" && way!="ちらつき 引き .15" && way!="Touch 触れる") continue;
                int ok=0,all=0,took=0,wrong=0,closed=0;
                for(const auto& how:helds) if(how.group==t.group) for(const Vec slant:{Vec{},Vec{.35f,0,0},Vec{-.35f,0,0},Vec{0,.35f*t.push.z,-.35f*t.push.y},Vec{0,-.35f*t.push.z,.35f*t.push.y}}){
                    if(t.how!=Push && dot(slant,slant)>0) continue;
                    if(t.how>=Thumb && !(s.touch || s.trigger>0)) continue;         // the thumb of a hand that points means nothing
                    const auto r=work(stage,t,side,how,s,slant);
                    ++all;
                    const bool good=r.right==1 && !r.wrong;
                    ok+=good;
                    if(good) continue;
                    wrong+=r.wrong>0;
                    if(r.took){++took;++why[std::string(s.name)+": 操縦桿・レバーに取られた"];}
                    else if(r.wrong) for(int id:r.got){if(id!=t.id) ++why[std::string(s.name)+": 代わりに "+idName(id)];}
                    else if(!r.points){++closed;++why[std::string(s.name)+": 指さしと見ない（指 "+std::to_string(r.index).substr(0,4)+"）"];}
                    else ++why[std::string(s.name)+(r.right>1?": 2 度押した":": 当たらない")];
                }
                if(!all){if(print) std::printf(" | -");continue;}
                if(print) std::printf(" | %d/%d",ok,all);
                bad+=ok!=all;
                if(print) continue;
                // Straight it works everything, and so it does on its trigger, in every stage. A firm pull closes the hand, and its thumb works alone. A hand with its stick on the
                // glove works only with its finger off the trigger (BACKLOG 170): there it is the gun's.
                int want=all;
                const bool thumb=t.how>=Thumb;
                if(stage==Loose && s.touch) want=0;
                else if(way=="引き .60"){if(stage==Tracing) continue;want=thumb?all:0;}
                else if(s.touch) want=all-known(stage,t,side,s);
                if(ok!=want){++failures;std::printf("%s: %s %s, %s: %d of %d, not %d\n",stageName[stage],t.name,side?"右":"左",s.name,ok,all,want);}
            }
            if(print){std::printf("\n");for(const auto& [what,n]:why) std::printf("      %s %d\n",what.c_str(),n);}
        }
    }
    return bad;
}
// The hands of a headset session once more (hands.tsv), as if their forefinger had lain on the trigger all the time: what they work on their way to something else, and
// whether they still get hold of the sticks.
struct Replay {int all{},own{},extra{},grabs{},lost{},unasked{};long long frames{},apart{};std::map<int,int> by;};
Replay again(const std::vector<handreplay::Frame>& frames,Stage stage,int touch,float trigger){
    static Pipeline drawn;
    constexpr XrTime near_=600'000'000;
    Flight f;
    Display::exposed(f.cabin,&drawn);
    if(stage==Cold) Display::begin(f.cabin);
    std::vector<std::pair<XrTime,int>> did[2],was[2],took[2],held_[2];
    Seen watch(f.cabin);
    bool latched[2]{};
    Replay r;
    const handreplay::Frame* last=nullptr;
    for(const auto& now:frames){
        if(last && now.time<=last->time) continue;
        HandInput hands[2]{now.hands[0],now.hands[1]};
        for(int i=0;i<2;++i){
            hands[i].touch=float(touch);
            if(touch>=0 && !now.held[i]) hands[i].trigger=std::max(hands[i].trigger,trigger);
        }
        f.cabin.levers.toggle=now.toggle;
        f.cabin.track(hands,now.pair(),true);
        ++r.frames;
        for(int i=0;i<2;++i){
            std::vector<int> got;
            if(i==0) watch.see(f.cabin,0,got);
            else if(f.cabin.ignition.worked[1]>=0) got.push_back(IdSwitch+f.cabin.ignition.worked[1]);
            for(int id:got) did[i].push_back({now.time,id});
            if(last && now.presses[i]!=last->presses[i] && !now.held[i]) was[i].push_back({now.time,0});
            const bool has=f.cabin.levers.side[i].latched;
            if(has && !latched[i]) took[i].push_back({now.time,0});
            if(now.held[i] && last && !last->held[i]) held_[i].push_back({now.time,0});
            r.apart+=has!=now.held[i];
            latched[i]=has;
        }
        if(f.cabin.cut.on) f.cabin.leaveCut();
        if(stage==Cold && f.cabin.ignition.powered && !f.cabin.starting()) Display::begin(f.cabin);
        last=&now;
    }
    const auto has=[&](const auto& in,XrTime t){return std::ranges::any_of(in,[&](const auto& x){return std::abs(x.first-t)<near_;});};
    for(int i=0;i<2;++i){
        for(const auto& [t,id]:did[i]){
            ++r.all;
            // What is no switch of the start is told without its hand.
            if(has(was[0],t) || has(was[1],t)) ++r.own;
            else{++r.extra;++r.by[id];}
        }
        r.grabs+=int(took[i].size());
        for(const auto& [t,_]:held_[i]) r.lost+=!has(took[i],t);
        for(const auto& [t,_]:took[i]) r.unasked+=!has(held_[i],t);
    }
    return r;
}
void replays(int n,char** files){
    std::vector<std::vector<handreplay::Frame>> runs;
    for(int k=0;k<n;++k) runs.push_back(handreplay::read(files[k],indexProfile));
    struct Way {const char* name;int touch;float trigger;};
    for(const Stage stage:{Flying,Cold}) for(const Way& w:{Way{"記録のまま",-1,0},{"離す",0,0},{"触れる",1,0},{"触れる 引き .20",1,.20f},{"触れる 引き .30",1,.30f},{"触れる 引き 1.0",1,1.f}}){
        Replay all;
        for(const auto& run:runs){
            const auto r=again(run,stage,w.touch,w.trigger);
            all.all+=r.all;all.own+=r.own;all.extra+=r.extra;all.grabs+=r.grabs;all.lost+=r.lost;all.unasked+=r.unasked;all.frames+=r.frames;all.apart+=r.apart;
            for(const auto& [id,c]:r.by) all.by[id]+=c;
        }
        std::printf("%s | %s | 動いた %d（記録で押した時 %d、ほか %d） | 握った %d 握れない %d 余分な握り %d | 握りが記録と違うコマ %lld / %lld |",stageName[stage],w.name,all.all,all.own,all.extra,all.grabs,all.lost,all.unasked,all.apart,2*all.frames);
        for(const auto& [id,c]:all.by) std::printf(" %s %d",idName(id),c);
        std::printf("\n");
    }
}
}
int main(int argc,char** argv){
    std::setvbuf(stdout,nullptr,_IOFBF,1<<16);
    std::vector<Vertex> mesh;
    if(argc>1 && std::strlen(argv[1])>8){
        if(!::cabin(argv[1],mesh)){std::printf("no cabin\n");return 2;}
        HandSolidParts::fill(panels,std::span<const Vertex>(mesh));
        --argc;++argv;
    }
    if(argc>1 && std::string(argv[1])=="starter"){starterNumbers();return 0;}
    if(argc>1 && std::string(argv[1])=="grabs"){grabs(true);return failures!=0;}
    if(argc>1 && std::string(argv[1])=="beside"){besideDisplay(true);return failures!=0;}
    if(argc>2 && std::string(argv[1])=="replay"){replays(argc-2,argv+2);return 0;}
    // one STAGE THING SIDE STANCE POSE: that one picture by picture.
    if(argc>6 && std::string(argv[1])=="one"){
        const Stage stage=Stage(std::atoi(argv[2]));
        const auto all=things(stage);
        const Thing& t=all.at(size_t(std::atoi(argv[3])));
        const int side=std::atoi(argv[4]);
        const Stance& s=stances[std::atoi(argv[5])];
        int n=std::atoi(argv[6]);
        for(const auto& how:helds) if(how.group==t.group && n--==0){
            std::printf("%s %s %s\n",t.name,side?"右":"左",s.name);
            const auto r=work(stage,t,side,how,s,{},true);
            for(int id:r.got) std::printf("  -> %s\n",idName(id));
        }
        return 0;
    }
    if(argc>1 && std::string(argv[1])=="table"){table(true);return failures!=0;}
    table(false);
    grabs(false);
    besideDisplay(false);
    std::printf("%s: %d\n",failures?"FAILED":"passed",failures);
    return failures!=0;
}
