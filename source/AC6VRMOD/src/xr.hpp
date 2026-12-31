#pragma once
#include <windows.h>
#include <d3d12.h>
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D12
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "aim_level.hpp"
#include "stereo.hpp"
#include "ac6_blit.h"
#include "cockpit.hpp"
#include "panel_memory.hpp"
#include "master_volume.hpp"
#include "core_fit.hpp"
#include "panel_mask.hpp"
#include "coop_garage_layer.hpp"
#include "pause_menu_layer.hpp"
#include "coop_skip_layer.hpp"
#include "voice_mark.hpp"
#include "view_mode.hpp"
#include "view_notice.hpp"
#include "hud_glass.hpp"
#include "view_surround.hpp"
#include "view_pad.hpp"
#include "menu_stick.hpp"
#include "menu_press.hpp"
#include "view_screen.hpp"
#include "pad.hpp"
#include "voice_radio.hpp"
#include "cabin_damage.hpp"
#include "marker_frame.hpp"
#include "scene_step.hpp"
#include "choice_pad.hpp"
#include "repair_once.hpp"
#include "haptics.hpp"
#include "picture_time.hpp"
#include "hand_line.hpp"
#include "xr_pace.hpp"
#include "unseen_rate.hpp"
#include "xr_relink.hpp"
#include "view_mode.hpp"
#include "desktop_notes.hpp"
#include "desktop_start.hpp"
#include "start_press.hpp"
#include "start_hold.hpp"
#include "lying_hands.hpp"
#include "desktop_keys.hpp"
#include "smaa.hpp"
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
#include "voice_service.hpp"
#include "voice_lobby.hpp"
#include "voice_squad.hpp"
#include "arm_trace_exchange.hpp"
#include "voice_cabin.hpp"
#include "voice_worn.hpp"
#include "front_again.hpp"
#endif
#include "reshade_addon.h"
#include "hud.h"
#include <string_view>
#include <vector>

namespace ac6 {
struct Tracking {
    XrTime time{};
    XrView eyes[2]{{XR_TYPE_VIEW},{XR_TYPE_VIEW}};
    float aspect{};
    bool recenter{};
    bool filterBob{};
    bool cinema{};
    bool plain{};   // the game's own view (view_mode.hpp): its camera, no seat, no cabin
    bool riding{};  // a cutscene seen from the seat: the game's camera is the scene's, the seat stays on the AC
    std::optional<BodySample> body;
    Vec home{}; // seat shift of this frame, for Limits::home
};

// Borrowed only by the first copy(). The isolated atlas is immutable (PS SRV).
// The producer must identify the capture and its display time independently.
struct HudTransfer {
    ervr::HudFrame capture;
    MarkerHud source;
    ID3D12Resource* atlas{};
    std::span<const MarkerInk> ink;
    std::span<const WorldMarker> targets;
    std::optional<VehicleSight> sight;
    // Optional original widget upload. When present, atlas starts at COPY_DEST.
    ID3D12Resource* upload{};
};

// Present thread only. One frame may span the engine's next render interval.
class Display {
    // What the lenses hide (AC6VR_COARSE_UNSEEN, lens_mask.hpp). Asked again when the runtime says that it changed.
    PFN_xrGetVisibilityMaskKHR visibilityMask{};
    std::array<lens::Eye,2> lensOf;
    bool lensRead{};
    void readLenses();
    struct Chain {
        XrSwapchain handle{};
        XrExtent2Di extent{};
        std::vector<XrSwapchainImageD3D12KHR> images;
        bool held{};
        bool kept{};            // begun for a picture that was not finished: still ours, the next one is drawn into it
        uint32_t index{};       // of the image that is held or kept
    } target[3];
    ID3D12CommandQueue* queue{};
    ID3D12Fence* ready{};
    HANDLE completedEvent{};
    uint64_t ticket{};
    bool hasHud{}, loggedOptics{};
    bool releaseImages(bool completePair,const XrFrameEndInfo& end);
    bool waitOnCpu{};
#ifndef AC6VR_SIMULATED_XR
    std::unique_ptr<pace::FramePump> pump; // xrWaitFrame to xrEndFrame on a thread of their own; AC6VR_PACED=0: none
    std::array<XrSwapchain,3> lent{}; // images of this frame, given back by the pump
    unsigned lending{};
    LastPicture picture;    // the direct loop's last one, shown again while there is no new one
#endif
    XrResult endFrame(const XrFrameEndInfo& end);
    bool sharpen{};
    // The game's picture without the stairs along its edges (smaa.hpp), in or out for both eyes of a pair.
    struct Smoother {
        smaa::Pass pass;
        smaa::Smoothed last;
        const Eye* at{};
        int eye{},columns{80};
        bool in{},told{};
        uint64_t toldAt{};
        unsigned lines{};
        void pair(const Pair& p);
    } smoother;
#if defined(AC6VR_FITTING) || defined(AC6VR_SIMULATED_XR)
    bool fitting{},fittingBody{},fittingPower{};
    XrTime fittingExit{};
#endif
    XrTime lastDisplay{};
    XrDuration displayPeriod{},longestInterval{};
    XrDuration pictureStep{};   // between two frames, a running mean
    unsigned pictureAhead{};
    ervr::Dx12Frame leftSource{}; // Borrowed until finish(), identity checks only.
    unsigned partial{},rightBlitFailures{},missingHud{},suppressed{};
    unsigned sampled{}, late{}, discarded{}, gaps{}, flat{}, projected{}, hudFrames{};
    bool createChain(int index,uint32_t w,uint32_t h);
    bool separate{};             // a HUD of its own was asked for
    relink::End end_{relink::End::none};
    relink::Silence silence;
    void lose(relink::End why){lost=true;if(end_==relink::End::none) end_=why;}
    bool broken(){lose(relink::End::broken);return false;}
    void drop(bool closing);
    // viewmode::desktop(): no OpenXR at all. The pictures are our own, one eye and the HUD, and the clock is the PC's.
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>,3> own;
    bool connectWindow(const ervr::Dx12Frame&);
    std::optional<Tracking> startWindow(float aspect);
    void windowHands();
    void padHands();
    void followPad(const XINPUT_GAMEPAD& pad,bool hold,bool scan,const Stands& stands,float dt);
    // The cabin with the seat at `home`, before the camera of this frame: as the last pictures had it.
    Stands stands(Vec home) const {return {Pair::shifted(Pair::leaned(menuPose,menuTilt),home),Pair::shifted(menuPose,home)};}
    bool followed{},followToggle{};             // padHands() has given the hands of this frame; the player's own F10 meanwhile
    void unfollow(){
        if(!std::exchange(followed,false)) return;
        cockpit.levers.toggle=followToggle;
        startHands.clear();
        handsAt=0;
    }
    LyingHands lying;
    static constexpr float noHand=1;            // seconds in the cabin without a controller: then the hands are the pad's
    desktop::StartHands startHands;
    desktop::StartPress startPress;             // the one press that sends them to the switches
    void startPresses(int pad,int key);
    bool playing{};                             // scene::Step::play
    bool pushing{};                             // they start the cabin because of a press, also for a player with VR hands
    XrTime pressAt{};
    uint64_t pressSeen{};                       // when the cabin last looked for a press
    XrTime handsAt{};
    desktop::TurnStick turning;
    bool byKeys{};   // the player used the keyboard or the mouse last, not the pad
    Vec windowAim{}; // of the last pair
    bool windowFront{true};
    bool windowTalk{};
    XrInstance instance{};
    XrSession session{};
    XrSpace space{};
    XrPosef menuPose{};
    Rot menuTilt{0,0,0,1};       // Pair::tilt of the last pictures: Pair::leaned(menuPose,menuTilt) is where the cabin was seen, for what asks before the camera
    // Only the submitted quad moves. Pair::panel also anchors the cockpit
    // and hand tracking and must stay at its original two-metre reference.
    Vec uiOffset{};
    float uiWidth=2.8f;
    float screenAt=viewscreen::kFar;    // metres to the HUD of the game's own view, AC6VR_NORMAL_HUD_M
    viewnotice::Layer noticeLayer;
    std::wstring noticeText;
    float toldFov{};
    unsigned fovLines{};
    bool noticeJapanese{};
    bool restartOnPad{};                                   // Vive and WMR have no A: the lower part of the right pad is it (controllers.hpp)
    RebootNotice rebootNotice;
    XrTime noticeAt{};
    std::vector<XrTime> localChanges;
    XrTime appliedChange{};
    XrActionSet controls{};
    XrAction stick{};
    XrAction gripPose{},pressure{},pressureForce{};
    XrAction leftStick{},trigger{},primary{},secondary{},click{};
    XrAction padAxis{},padPress{},menuButton{}; // controllers.hpp
    XrAction haptic{},fingers{},triggerTouch{},thumbTouch[4]{};
    int touchWas[2]{-1,-1},touchLines{};
    XrDuration shortest[2]{};           // of a vibration, by the controller in the hand (controllers.hpp)
    std::shared_ptr<std::array<std::atomic<float>,2>> tones=std::make_shared<std::array<std::atomic<float>,2>>();   // Hz, by the same; 0 = the runtime's own
    bool feelKey{};                     // Page Down, for a recorded check only (feel)
    int feelTicks{};
    haptics::Nanos feelAt{};
    Buttons buttons[2]{};
    controllers::PadZone padZone[2];
    controllers::MenuTap menuTap[2];
    // While the game shows a menu the controllers are an ordinary gamepad.
    controllers::MenuPad menuPad;
    controllers::PlayPad playPad;       // on top of it, in a sortie seen in the game's own view
    controllers::MenuStick menuStick;   // on top of it, in a menu: the right stick selects as well
    controllers::MenuPress menuPress;   // and where no AC is flown the sticks pressed in: SELECT and START (173)
    bool ashore{};
    bool menuPaused{};
    bool pageAwaited{};         // the menu is only supposed: the game has not opened it yet (page_wait.hpp)
    std::optional<XINPUT_GAMEPAD> menuOutput;
    // The question in the middle of a mission: the thumbs as they are, and what they answer.
    choice::Gate chooser;
    controllers::PadZone choiceZone[2];
    // For the sticks on the gloves: asked for, and the pilot's own hands; what a wand asks for with its menu button; the weapons are the hands' own.
    bool detachAsked{},detachMay{},detachShift[2]{},detachLive{},detachShot[2]{};
    unsigned detachLines{};
    bool atGrip(int hand) const;        // the list of what is gripped in the cabin
    RepairOnce repair;                  // the key of the cabin and the left hand: one kit
    // What the hands say on their sticks, or free under ARM TRACE.
    XINPUT_GAMEPAD handsPad(AuxSwitches::Slot event) const {
        // A hand with its stick on the glove (160): by its thumb, as under ARM TRACE, and with its weapons.
        if(cockpit.detach.any())
            return cockpit.detach.pad(traceMask(),cockpit.levers,cockpit.levers,buttons,buttons,event,cockpit.ignition.pausePulse);
        return armtrace::pad(traceMask(),cockpit.levers,buttons,event,cockpit.ignition.pausePulse);
    }
    bool questionUp{};
    int choiceLogged{};
    unsigned choiceLines{};
    void sampleChoice();
    bool gameMenu{};
    // AC6VR_HANDS, on unless 0: the levers work without F11, which then switches the
    // controllers off and on. `paired`: a frame reached both eyes, the last one or one less than
    // pairGrace before it. A load drops single pairs (12-23, 41u), and the picture before stays in
    // sight then (xr_layers.hpp): the gauges must not jump to the panel and back for it, nor a held
    // lever let go. Nothing reaches the game in such a frame (padStands).
#if defined(AC6VR_FITTING) || defined(AC6VR_SIMULATED_XR)
    bool handsAuto{};
#else
    bool handsAuto=true;
#endif
    bool handsOff{},paired{};
    static constexpr XrDuration pairGrace=250'000'000;
    XrTime pairedAt{};
    unsigned armLines{};
    bool controllersLive() const {return handsAuto?!handsOff:armedPad;}
    // So they are in the game's own view, all the time.
    bool menuPlay() const {return (gameMenu || cockpit.plain) && controllersLive();}
    controllers::Pad samplePad(int hand);
    void sampleMenu();
    bool gripTaken(int hand) const;
    void autoArm();
    void logControllers();
    armtrace::HandGate handGate[2];
    bool armedPad{},armKey{};
    XrSpace gripSpace[2]{};
    XrTime seenTime[2]{};                    // when the place of the hand was last known
    XrSpaceLocationFlags placeFlags[2]{};    // as logged
    int placeLines{},feltLines{};
    XrPath handPath[2]{};
    HandInput hands[2]{};
public:
    handline::Seen handsKept;                // of the last frame, for the record of a headset session
private:
    HandHold holds[2]{handhold::of({},0),handhold::of({},1)};  // by the controller in the hand
    bool toggleKey{},pilotKey{},ignitionKey{},filterKey{},filterBob{};
    bool cinemaKey{},damageKey{};
    bool staleHold{};       // of the button that sends the hands to the switches (followPad)
    bool sortieCabin{};  // cold because of a sortie, not because of F6
    bool riding{};       // scene::Step::riding: hands move, levers and buttons do nothing
    void sampleGrips();
    // Everything the hands feel (haptics.hpp). tick() for a switch, a ring: at once, over the game's own rumble.
    haptics::Output pulses;
    // The runtime callback can outlive Display. Only log on the XR thread.
    struct HoldFeedback {
        std::atomic<unsigned> plays{},errors{};
        std::atomic<int> result{};
    };
    std::shared_ptr<HoldFeedback> holdFeedback=std::make_shared<HoldFeedback>();
    bool holdReported{};
    unsigned holdStart{},holdErrors{};
    aimlevel::ViewBack viewKey;
    haptics::Record rumbles;
    bool quiet{};               // the game is paused or loads
    unsigned rumbleLines{};
    void tick(int hand,float strength,XrDuration length);
    void feel(bool live);
    LookUp lookUp;      // the recentre that the seat lever has asked for
    bool f1Held{},bodyRequested{};
    bool resetFocus=true;
    void inhibitReset(){f1Held=true;}
    std::optional<aimlevel::Hand> rightThumb;    // raw active right stick from the latest XR sync
    armtrace::Session traceInput;
    XrTime traceTime{};
    // SYSTEM and the seat ring in a cabin that does nothing else yet, or no more (BACKLOG 197). The pad of the hands is there for them
    // alone then, and only for as long as the game needs to read the press.
    bool handsHeard{};          // the controllers are the game's: no dashboard, no other window (pollReset)
    XrTime systemAt{};          // the last such press
    ULONGLONG menuAskedAt{};    // of any press for the menu
    static constexpr XrDuration systemKeeps=250'000'000;
    bool systemOnly() const {
        return cockpit.systemMay && !lost && !cockpit.traceBoundary && cockpit.ready() && !cockpit.plain && !cockpit.cinema && !riding && cockpit.outOfAction();
    }
    bool menuAsked{};           // the menu that is open is the one that was asked for in the cabin
    // The pause menu of a sortie whose cabin is dark. The menus of the garage, and what stands while the sortie is made, are not that.
    bool darkMenu() const {return gameMenu && menuPaused && !riding && unstarted();}
    // A tutorial window opened while the cabin was dark. The game stands still behind it, and it waits: it is seen as soon as the picture
    // stands, or once the pilot has asked for the menu, which he cannot have before that window is closed.
    bool windowShown{};
    bool attachedActions=false;
    // The gauges in the cockpit only (AC6仕様 87), always. It holds back wherever the whole HUD has to be read
    // or the gauges are not lit.
    bool splitShown{};
    // They stay there over a hitch, however long: nothing else was seen meanwhile. `paired` is for what the hands hold.
    bool splitHeld{};
    unsigned splitLines{};
    bool splitLive() const {
        return !cockpit.plain && splitHeld && hasHud && !gameMenu && cockpit.ready() && !cockpit.cinema && !riding &&
               !cockpit.starting() && !cockpit.damage && cockpit.damageState()!=2 && !cockpit.ignition.pausePulse;
    }
    // The HUD is drawn on the display of the cabin, in each eye (hud_glass.hpp). Not a page of the game, which is read as a
    // whole, nor what else is written on the panel: they stay on it.
    hudglass::Glass glass;
    bool glazed{};              // for this pair, as decided at its first eye
    // The circle stands where the AC aims (hud_aim.hpp).
    hudaim::Follow aimed;
    hudaim::Spot ring;
    hudaim::Watch ringWatch;
    XrTime ringTold{};
    unsigned ringLines{};
    void followAim(const Pair& pair);
    bool pageOpen() const {return gameMenu || cockpit.covered || riding;}
    bool glassLive() const {
        return cockpit.ready() && hudEnabled() && hudPicture.valid && hudPicture.tex && hudPicture.texOverWhite && instrumentSource==hudPicture.tex && !transferHud.valid &&
               !viewmode::desktop() && !viewmode::dark() && !cockpit.plain && !cockpit.cinema && !pageOpen() && !cockpit.starting() &&
               cockpit.damageState()!=2 && !skipShown && reportFace.line==report::Face::Line::none &&
               pauseFace.screen==pausemenu::Screen::closed && pauseFace.name<0;
    }
    // This frame's HUD is on its panel, and the cabin's state lets it be seen.
    bool hudStands() const {
        if(glazed || (cockpit.reboot.obeys && !cockpit.plain && !cockpit.cinema)) return false;
        // On the monitor the game's own menu is nowhere else to be seen, also over a dark cabin. In the headset it can be
        // worked while the AC lies there (menuPlay), so it is seen then, too. Before it opens the ordinary UI still stands there: not that.
        // `reboot.lost`: the squad is down, dark until the next world.
        const bool down=cockpit.damageState()==2 || cockpit.reboot.lost,menu=gameMenu && !(pageAwaited && down);
        return (copiedEyes&4) && !viewmode::dark() && (cockpit.plain || cockpit.cinema || cockpit.ride.writes(cockpit.starting()) || (viewmode::desktop() && menu) ||
                                                      (!cockpit.starting() && (!down || menu)) ||
                                                      (cockpit.cut.on && gameMenu) || darkMenu() ||      // and after REBOOT, or before the start, for the way home
                                                      (cockpit.covered && windowShown));
    }
    XrPosef panelAt(XrPosef menu) const {
        menu.position=plus(menu.position,rotate(menu.orientation,uiOffset));
        return menu;
    }
    PanelMask panelMask;
    ID3D12Resource* instrumentSource{};
    ervr::HudFrame hudPicture{};        // the UI of this frame, as it was captured
    viewsurround::Surround surround;
    std::optional<CinemaMask> beyond;   // where the HUD's board is in the eye that is copied: a fade goes on around it
    using HudBoard=hudglass::Board;
    HudBoard hudBoard(const Pair& pair) const;
    void bindReset();
    bool pollReset();
    bool localInput(bool foreground,bool f1,bool f10,bool f11,bool f7);
    void trialInput(bool foreground,bool boot,bool filter,bool cinema,bool damage);
    XrTime begun{};
    int64_t runtimeShift{};      // the runtime's time minus the clock of picture_time.hpp
    bool toldTime{};             // of this connection: the runtime told it
    XrTime newest{},shift{};     // our time = the runtime's + shift: it only goes on, whatever a new runtime counts from
    unsigned copiedEyes{};
    bool running=false, lost=false, recenter=true;
    DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    ervr::Dx12Blitter blit;
    GarageLayer garageLayer;
    pausemenu::Layer pauseLayer,windowLayer;
    desktop::WindowNotes windowNotes;
    bool scanWas{};      // for the log
    void rebootLine(XrTime now,std::wstring_view key); // of the normal view, while there is no other line
    pausemenu::Face pauseFace;
    report::Face reportFace;
    std::optional<bool> startupNext;  // chosen in the pause menu, for the next sortie
    coopskip::Layer skipLayer;
    bool skipShown{};
    voicemark::Layer micLayer;          // the lamp of the microphone on the flat screens of the garage
    voicemark::Face micFace;
    bool pauseSync{};
    Cockpit cockpit;
    SeatHomeFile seatFile;
    DeckFile deckFile;
    bool decksSaid{};           // LEVER POSITION SETTING, as last told
    void keepSeat();
    // Last logged state of the seat lever, the ejection ring and the starter.
    struct {int seat=-1,ring=-1,pull=-1,power=-1,system=-1,pitch=-1,decks=-1;bool mute{},cut{},lit{};} logged;
    void logCabin();
    MarkerFrame markers;
    Microsoft::WRL::ComPtr<ID3D12Resource> markerAtlas;
    XrTime markerTime{};
    ervr::HudFrame transferHud{};
    VoicePower voicePower{};
    bool newAc{};                       // a sortie or a retry has begun (follow)
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    CabinVoice hurt;                    // what the state of the AC does to the voice of the lobby (lobbyCabin)
    bool voiceFocus{},voiceInput{};
    VoicePlace speakersAt{};            // the radio's speakers from the head in the last pair
    HeadsetWorn headset;
    FrontAgain frontAgain;              // after the headset's menu, with another window in front
    unsigned frontLines{};
    bool knowsWorn{};                   // the runtime tells who has it on (XR_EXT_user_presence)
    std::optional<VoiceRoom> voiceRoom;
    CabinDamage cabinDamage;
    bool voiceDown{};
    friend class GaragePresent;
    friend class armtrace::Exchange;
    RestartHands seatKey{};
    std::optional<RestartHands> submittedHands;
    // Runs after successful EndFrame and before the next action sync.
    void submittedSeat(const Pair* pair){
        submittedHands.reset();
        if(!pair || lost || begun || !voiceFocus || !voiceInput || !voiceDown ||
           !cockpit.inputPaused || cockpit.cinema || cockpit.damage || cockpit.starting() ||
           cockpit.traceBoundary || cockpit.traceSession || !pauseSync ||
           !cockpit.switchesMapped || !cockpit.handModelVisible() || cockpit.ignition.pausePulse ||
           !pair->sampledTogether(seatKey.when) || traceTime!=seatKey.when ||
           rosterTime!=seatKey.when || (copiedEyes&3)!=3) return;
        submittedHands=RestartHands::capture(seatKey,pair->cabin(),hands);     // on the starter where it is seen
        if(!submittedHands) return;
        submittedHands->switches=cockpit.ignition.ready();
        // The starter goes by the finger that is seen, as every other switch.
        cockpit.asSeen(*submittedHands);
    }
    std::optional<RestartHands> restartInput() const {return submittedHands;}
    void clearDamage() noexcept {
        cabinDamage.reset();
        cockpit.liveDamage=0;
        cockpit.inputPaused=false;
        hurt.rest();
    }
    XrTime rosterTime{};
#endif
    bool events();
    bool blitImage(const ervr::Dx12Frame&,int,const Eye*,const ervr::HudFrame* hud=nullptr,
                   const GaragePass* garage=nullptr);
    bool ok(XrResult r,const char* op);
public:
    // Shown every finished image just before the runtime gets it back, as a render
    // target: 0 and 1 the eyes, 2 the HUD panel, 3 the flat panel. Must not wait.
    struct ImageSink {
        void* context{};
        void (*call)(void*,ID3D12CommandQueue*,ID3D12Resource*,int,XrTime) noexcept{};
    } imageSink;
    Display()=default;
    // Present thread, before the first eye. No VC or menu fallback.
    void updateArmTrace(const armtrace::Session& session){
        if(!copiedEyes) traceInput=session.current(begun)?session:armtrace::Session{};
    }
    std::optional<armtrace::Frame> traceOutput(XrTime time) const {
        if(lost || time<=0 || time!=traceTime || !cockpit.traceSession) return {};
        return cockpit.armPose;
    }
    bool prepareMarkers(const Pair& pair,ID3D12Resource* atlas,std::span<const WorldMarker> targets,
                        const std::optional<VehicleSight>& sight={}){
        if(!pair.sampledTogether(begun) || copiedEyes || markerTime==begun || !atlas) return false;
        markers.build(pair,targets,sight);
        if(markers.draws(begun,0).empty() && markers.draws(begun,1).empty()) return false;
        markerTime=begun;
        markerAtlas=atlas;
        return true;
    }
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    // Present thread. Call with the current authenticated sortie, never
    // guessed peers from a preview, a save or an unrelated Steam lobby.
    // Present-thread only, before either eye. No fallback to on-screen AP.
    bool updateLocalDamage(const CabinDamage::Frame& frame){
        return begun && !copiedEyes && frame.nowNs==begun && !lost &&
               !(voiceRoom && rosterTime==begun) && cabinDamage.stage(frame);
    }
    template<class Vertex>
    bool attachDischarge(CockpitSparks::Native& provider,std::span<const Vertex> rawCab03){
        return !begun && cabinDamage.attach(provider,rawCab03);
    }
    void detachDischarge(){cabinDamage.detach();}
    // A sortie with friends (coop_air.hpp): the COM switch, both hands of the pair that was shown while the cabin is
    // dark, and the REBOOT line of the centre LCD.
    VoicePanel& radio(){return cockpit.voice;}
    // What the left panel keeps over a start of the game (panel_memory.hpp).
    panelmemory::Panel panel() const {return {cockpit.master.place,cockpit.voice.mute,panelmemory::steps(cockpit.voice.volume)};}
    void panel(const panelmemory::Panel& p){
        const auto is=panel();
        cockpit.master.put(p.lever);
        cockpit.voice.mute=p.mute;
        if(p.volume!=is.volume) cockpit.voice.volume=panelmemory::volume(p.volume);
    }
    bool turnsVolume() const {return cockpit.voice.adjusting();}
    bool hasMaster() const {return cockpit.hasMaster();}    // the lever of the volume of everything stands in this cabin
    bool masterMoved(){return std::exchange(cockpit.master.moved,false);}
    // What the cabin lends the voice of the lobby (voice_lobby.hpp), once per present, with or without a pair of eyes.
    // `over`: nothing of what was wrong with the last AC is left: the garage, AC TEST, a load, the page of a mission's end.
    // `fell`: the number of the own shutdown while the AC lies there, as the game has it, 0: it is up. The game's own view
    // has no shutdown on the voice.
    LobbyCabin lobbyCabin(bool over,uint64_t fell){
        if(const bool fresh=std::exchange(newAc,false);fresh || over){hurt.reset();fell=0;}
        const auto now=CabinVoice::clock();
        hurt.step(now,cockpit.plain?0:fell);
        return hurt.lend(cockpit.voice,speakersAt,now);
    }
    void microphone(const voicemark::Face& face){micFace=face;}
    std::optional<RestartHands> starterHands() const {return submittedHands;}
    void showReboot(const Cockpit::Reboot& now){cockpit.reboot=now;}
    void updateVoiceSquad(const std::optional<VoiceSquad>& squad,bool playing=true){
        if(!begun || copiedEyes || rosterTime==begun) return;
        std::optional<VoiceRoom> next;
        if(squad && begun && !copiedEyes && squad->frameNs==begun) next=squad->room;
        switchVoiceRoom(voiceRoom,next,voicePower,cabinDamage);
        voiceRoom=next;
        rosterTime=begun;
        voiceDown=voiceRoom && squad->down;
        seatKey={};
        if(voiceDown && playing)
            seatKey={begun,voiceRoom->lobby,voiceRoom->session,voiceRoom->sortie,
                     voiceRoom->self,voiceRoom->voiceLease,squad->localShutdown,squad->localActor};
        if(voiceRoom)
            cabinDamage.stage({begun,voiceRoom->sortie,squad->localActor,squad->health,playing,squad->down},
                              voiceRoom->session);
    }
#endif
#if defined(AC6VR_FITTING) || defined(AC6VR_SIMULATED_XR)
    bool beginFitting(){
        if(!cockpit.ready() || !cockpit.hasGloves() || !cockpit.hasPilot()) return false;
        fitting=true;
        fittingBody=fittingPower=true;
        fittingExit=0;
        armedPad=false;
        cockpit.showPilot=true;
        cockpit.enableIgnition(false);
        cockpit.levers.toggle=false;
        return true;
    }
    void fittingPanel(ID3D12Resource* panel){if(fitting) instrumentSource=panel;}
    bool fittingDone() const {return fittingExit && begun-fittingExit>=1000000000LL;}
#endif
#ifdef AC6VR_SIMULATED_XR
    // Explicit simulated input. A mock must never poll the shared desktop.
    bool simulatedKeys[11]{true};
    std::optional<uint64_t> simulatedViewUs; // deterministic hold times in the XR input tests
    bool simulatedFront{true};     // the window of the game
    bool simulatedWorn{true};      // the separate OpenXR user-presence signal
    void simulateHands(bool automatic){handsAuto=automatic;handsOff=false;}
    void showReboot(const Cockpit::Reboot& now){cockpit.reboot=now;}
    bool leverOutput() const {return armedPad;}
    XINPUT_GAMEPAD simulatedPad{}; // the player's own, where the hands only follow (desktop, or no hands on the controllers)
    bool simulatedPadPlays{};      // padPlays()
    bool simulatedStartKey{};      // Z
    void simulatedIgnition(bool on){cockpit.enableIgnition(on);}
    void simulatedDetach(bool on){viewchoice::choose(viewchoice::StickDetach,on);}
    void simulatedRest(bool on){cockpit.restHeld=cockpit.handsRest=on;}
    struct Totals {
        unsigned stereo,flat,empty,partial,suppressed,late,gaps,missingHud,rightBlitFailures;
        XrDuration longest;
    } lastTotals{};
    bool exclusiveActive() const {return splitLive();}
    bool cinemaActive() const {return cockpit.cinema;}
    const Cockpit& cabin() const {return cockpit;}
    unsigned damageLevel() const {return cockpit.damage;}
    bool hasPilot() const {return cockpit.hasPilot();}
    bool showingPilot() const {return cockpit.showPilot;}
    // In place of checkSwitchHand(), with the same arguments but the clock.
    void (*simulatedCheck)(void*,const HandInput (&)[2],const Buttons (&)[2],const Levers&,const XrPosef&,
                           const AuxSwitches&,const Ignition&,const XINPUT_GAMEPAD*,unsigned gloves){};
    void* simulatedCheckContext{};
    // Tests name their own file. The real one is never read or written here.
    void simulatedSeat(const std::filesystem::path& file){
        seatFile=SeatHomeFile{file};
        if(auto p=seatFile.load()) cockpit.seat.place(*p);
    }
    void simulatedDecks(const std::filesystem::path& file){
        deckFile=DeckFile{file};
        if(const auto to=deckFile.load()) cockpit.decks.place(*to);
    }
    const SeatHome& seat() const {return cockpit.seat;}
#endif
    Display(const Display&)=delete;
    Display& operator=(const Display&)=delete;
    ~Display();
    bool open(const ervr::Dx12Frame&,bool separateHud=false,const std::wstring& cabin={},relink::Link found={});
    // Present thread, once failed(): drops the whole connection. The cabin, the seat and every
    // switch stay as they are. connect() puts a new one in its place (xr_relink.hpp).
    void disconnect(){drop(false);}
    bool connect(const ervr::Dx12Frame&,relink::Link found);
    [[nodiscard]] relink::End ended() const {return end_;}
    static bool wantsClock();
    // Present thread, between frames, before start(). What the game's own state asks of the
    // cabin: cinema on and off at the cut, a cold cabin at a sortie. Nothing while unknown.
    void follow(const scene::Step& step);
    // Between frames. The game shows a menu or a cut: controllers::Menus. `paused`: it is the pause menu.
    void awaitsPage(bool on){pageAwaited=on;}       // after a shutdown nothing of the UI is seen as long as this is on
    void menus(bool open,bool paused=false,bool noFlight=false);     // `noFlight`: the presses of the sticks are SELECT and START (menu_press.hpp)
    // Present thread, every frame. The game is paused or loads: nothing of its rumble in the hands.
    void hush(bool on){if(on && !quiet) pulses.silenceGame();quiet=on;}
    // Between frames. The game waits for an answer, left or right (choice_pad.hpp).
    void question(bool up){questionUp=up;}
    bool questioned() const {return chooser.asking();}
    // Between frames. The game's own view or the cabin, as viewmode::cockpit() has it for the next frame.
    void look(bool plain,bool japanese);
    // One line under the reticle, in the game's own view only and for the next frame only: give it in every frame.
    void notice(std::wstring_view text){noticeText=text;}
    // Between frames only, seat-local right, up, distance and width in mm.
    bool setUiPlane(std::string_view millimetres);
    bool hudEnabled() const {return hasHud && !lost;}
    bool menuOpen() const {return gameMenu;}
    // On the monitor: a menu, or a tutorial window, which lies over the left of the HUD, is seen as in the game itself.
    bool hudWhole() const {return gameMenu || cockpit.covered;}
    // Before the first eye: the game's compass is to be seen in this frame, on the display of the cabin or over the picture on the monitor.
    bool compassSeen() const {
        if(!viewmode::desktop()) return glassLive();
        return hudEnabled() && hudPicture.valid && cockpit.ready() && !viewmode::dark() && !cockpit.plain && !cockpit.cinema && !pageOpen() &&
               !cockpit.starting() && cockpit.damageState()!=2;
    }
    // On the monitor, before finish(): the game's own picture of a mission is up, and friends go on talking.
    void talk(bool on){windowTalk=on;}
    bool starterHeld() const {return startHands.holds();}
    // In the headset with a gamepad alone the pilot's own hands follow that pad, as they do on the monitor. The game keeps the
    // pad: nothing of what the hands do with the sticks is sent.
    bool handsFollow() const {return followed;}
    // On the monitor the pictures are as large as the window: with another one, disconnect() and connect().
    bool fits(const ervr::Dx12Frame& f) const {return target[0].extent.width==int32_t(f.width) && target[0].extent.height==int32_t(f.height);}
    unseen::Rates::Lenses lenses(const Pair&);
    // Between the two eyes of a pair: the left one shows nothing of the game's picture, and so will the right one.
    bool shutdownBackdrop() const {
        return copiedEyes==1 && !viewmode::desktop() && cockpit.ready() && cockpit.shutdownBackdrop;
    }
    bool outsideHidden() const {return copiedEyes==1 && !viewmode::desktop() && cockpit.ready() && cockpit.outsideHidden;}
    unsigned traceMask() const {return cockpit.traceSession?cockpit.armPanel.mask():0;}
    // LEVER DETACH, and a stick is on its glove, in the cabin as it is seen: the right thumbstick to a side neither levels the aim nor brings the view
    // back, by itself or with a button (BACKLOG 233). Before the flat picture of a film and in the garage it does.
    bool sticksOff() const {return cockpit.detach.any() && cockpit.ready() && !cockpit.plain && !cockpit.cinema;}
    // A free hand can level the aim to bring the levers back within reach.
    // ARM TRACE, menus and the mission question keep their own thumbstick controls.
    std::optional<aimlevel::Hand> levelHand() const {
        if(cockpit.outOfAction() || cockpit.adjusting() || cockpit.handsRest || traceMask() ||
           gameMenu || cockpit.plain || cockpit.cinema || riding || questionUp || chooser.asking()) return {};
        if(sticksOff()) return {};
        const auto& lever=cockpit.levers.side[1];
        if(!lever.latched || !rightThumb) return rightThumb;
        // HandGate can mask the stick on re-grip. Use the physical axis for
        // edge detection so a masked frame cannot count as a return to centre.
        return aimlevel::Hand{rightThumb->x,rightThumb->y,lever.axis.y,buttons[1].stick.x < -aimlevel::kFar};
    }
    std::optional<aimlevel::Hand> viewThumb() const {return rightThumb;}
    void resetView(){recenter=true;}
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    // The headset shows the game with nothing over it, as the dashboard would be. Nothing: there is no session.
    std::optional<bool> focused() const {return running && !lost?std::optional(voiceFocus):std::nullopt;}
#endif
    bool leverHeld() const {return cockpit.levers.side[0].latched || cockpit.levers.side[1].latched || cockpit.detach.any();}
    // What the pad has to keep still for it.
    unsigned padTrace(bool held) const {return armtrace::padTrace(traceMask(),gameMenu,held);}
    // May this frame's pad reach the game? The levers want the frame in both eyes. A menu
    // is on the flat panel as often as in the cabin, and on neither while one changes to
    // the other: there the controllers are a gamepad all the way through.
    bool padStands(bool both) const {return both || menuPlay();}
    // AUTO SCAN must not press down in a menu.
    ScanRequest scanRequest() const {return menuPlay() || cockpit.handsRest?ScanRequest{}:cockpit.scan.request;}
    bool keyboard() const {return byKeys;} // of the player in front of the monitor
    // The game's option CAMERA UP / DOWN is on REVERSE (ac6_look_option.hpp). Before pad(), every frame.
    void lookReversed(bool on){cockpit.levers.lookReversed=on;}
    bool lookTurned() const {return cockpit.levers.lookReversed;}
    // A menu that is not for the hands: the start-up in the garage keeps it from sight, and the first moments of a shutdown are not
    // for choosing, unless he has asked for it. Then the pilot alone works MISSION FAILED in the dark, and who waits for his squad may
    // go (reboot.active).
    // On the flat screen, as the title, everything is seen.
    bool menuUnseen() const {
        // Off by his own key he may go home, or begin anew, as at any time.
        if(cockpit.handsRest && cockpit.damageState()!=2) return false;
        return paired && !cockpit.plain && !cockpit.cinema && !riding &&
               ((cockpit.starting() && !darkMenu()) ||
                ((cockpit.damageState()==2 || cockpit.emergency.dark()) && !cockpit.reboot.active && !cockpit.emergency.settled() && !menuAsked));
    }
    std::optional<XINPUT_GAMEPAD> pad() const {
        if(cockpit.reboot.obeys) return {};           // the host chooses
        if(menuPlay() && menuUnseen()) return {};
        // The starter and the seat ring still close the pause menu they opened.
        // Without a controller switched on there is nothing to add to the player's own pad.
        if(menuPlay() && !lost)
            return menuOutput && cockpit.ignition.pausePulse?switchPad({},AuxSwitches::None,true):menuOutput;
        // Off by the pilot's own key: the same, whatever the cabin shows (BACKLOG 145).
        // But for the answer to a question of the mission, which waits for nobody's power.
        if(cockpit.handsRest){
            if(!armedPad || lost || cockpit.traceBoundary || cockpit.inputPaused || !cockpit.ready() || cockpit.cinema || riding) return {};
            auto out=switchPad({},AuxSwitches::None,cockpit.ignition.pausePulse);
            if(!cockpit.ignition.pausePulse) chooser.put(out);
            return out;
        }
        // Shot down, with a squad to wait for: of all the controls only the seat ring is answered. The empty pad behind it
        // keeps the press until the game has read it (SwitchPulse).
        if(armedPad && !lost && !cockpit.traceBoundary && cockpit.reboot.active && !cockpit.reboot.queued && cockpit.ready() &&
           !cockpit.starting() && !cockpit.cinema && !riding && cockpit.damageState()==2)
            return switchPad({},AuxSwitches::None,cockpit.ignition.pausePulse);
        // Before the start, in it, and in every other moment of a shutdown: SYSTEM and the ring, and nothing else.
        if(systemOnly() && systemAt && traceTime>=systemAt && traceTime-systemAt<systemKeeps)
            return switchPad({},AuxSwitches::None,cockpit.ignition.pausePulse);
        if(!armedPad || lost || cockpit.traceBoundary || cockpit.inputPaused || !cockpit.ready() || cockpit.starting() || cockpit.cinema || riding || cockpit.damageState()==2) return {};
        // The side decks are being moved: the AC stands still. The seat ring and SYSTEM open the menu as ever.
        if(cockpit.adjusting()) return switchPad({},AuxSwitches::None,cockpit.ignition.pausePulse);
        // Scan is carried as a separate edge alongside this frame's live axes.
        auto event=chooser.allowed(cockpit.aux.pulse);
        if(event==AuxSwitches::Scan) event=AuxSwitches::None;
        auto out=handsPad(event);
        if(!cockpit.ignition.pausePulse && event==AuxSwitches::None)
            out.wButtons=WORD((out.wButtons&~XINPUT_GAMEPAD_DPAD_UP)|(repair.asks()?XINPUT_GAMEPAD_DPAD_UP:0));
        // The ACCESS key of the console, for as long as a finger holds it down (BACKLOG 74), along with all the rest.
        if(!cockpit.ignition.pausePulse && event==AuxSwitches::None)
            [](const auto& aux,XINPUT_GAMEPAD& p){if constexpr(requires{aux.access();}) if(aux.access()) p.wButtons|=XINPUT_GAMEPAD_Y;}(cockpit.aux,out);
        if(!cockpit.ignition.pausePulse) chooser.put(out);
        return out;
    }
    void instruments(const ervr::HudFrame& hud){
        if(hudEnabled() && hud.valid) hudPicture=hud;
        if(hudEnabled() && cockpit.ready() && hud.valid) instrumentSource=hud.tex;
    }
    bool copyHud(const ervr::Dx12Frame&,const ervr::HudFrame&);
    bool failed() const { return lost; }
    std::optional<Tracking> start(float aspect,bool* trackingGap=nullptr);
    // The frame that is open, 0 none.
    XrTime frameTime() const {return begun;}
    // Before start(): how many frames later than the frame it opens the picture asked for is shown (picture_pose.hpp).
    void ahead(unsigned frames){pictureAhead=frames;}
    bool copy(const ervr::Dx12Frame&,const Pair&,int eye,const HudTransfer* transfer=nullptr);
    // One eye's finished picture and the HUD's panel in front of it, for the window (window_mirror.hpp). Render targets,
    // ours until finish(). Nothing unless both eyes are there: then this frame is what the headset will show.
    struct Shown {
        ID3D12Resource* eye{};
        ID3D12Resource* panel{};    // none where the headset gets none either
        XrPosef pose{};
        XrExtent2Df size{};
        DXGI_FORMAT format{};
        ID3D12Resource* depth{};    // of the cabin in it, in DEPTH_WRITE; none without a cabin, and where nobody has asked for it (MIRROR)
    };
    std::optional<Shown> shown(const Pair&,int eye) const;
    bool finish(const Pair* completed=nullptr,const ervr::Dx12Frame* menu=nullptr,
                const GaragePass* garage=nullptr);
    // The pages over the pause menu (pause_menu.hpp) and the line of the bug report, drawn into the HUD panel.
    void pages(const pausemenu::Face& face,const report::Face& line){pauseFace=face;reportFace=line;}
    // The same over the game's own picture in the window: on the desktop, where it is not covered by the cabin's.
    void pagesOnWindow(const ervr::Dx12Frame& f,bool play); // `play`: a mission in the normal view
    // The VR settings among them (pause_settings.hpp). Between frames; the rows of the picture are the add-on's.
    options::Set settings() const;
    // Once a frame, between two pictures: which of the nine buttons at the right (options::kPad) was pressed, -1 none. Their lamps
    // follow the settings, whoever has changed them.
    int optionPress(){
        const auto now=settings();
        cockpit.optionPad.lit=options::lamps(now);
        cockpit.tagLit=now.there[options::AllyTag] && now.on[options::AllyTag];
        cockpit.detachLit=now.there[options::StickDetach] && now.on[options::StickDetach];
        if(cockpit.optionPad.pressed<0 && std::exchange(cockpit.tagPressed,false)) return options::kPadTag;
        if(cockpit.optionPad.pressed<0 && std::exchange(cockpit.detachPressed,false)) return options::kPadDetach;
        return std::exchange(cockpit.optionPad.pressed,-1);
    }
    // A hand has put the lever PITCH LOCK over since the last call: 1 locked, 0 free, -1 nothing.
    int pitchPut(){return cockpit.pitchLever.take();}
    // The same of DISPLAY below the centre display: 1 see-through, 0 normal, -1 nothing.
    int glassPut(){return cockpit.displaySwitch.take();}
    // And one of the levers SENS before the left (0) or the right stick: the stage 0..3, or -1.
    int sensePut(int side){return cockpit.sense.take(side);}
    // What it did: for three seconds on the centre display.
    void tell(const options::Told& t){if(t) cockpit.optionSay.say(t.code,t.what,t.value,t.count,t.at);}
    bool change(int row,int value); // false: not now, nothing was changed
    bool hasCabin() const {return cockpit.ready();}
    bool handsSeen() const {return cockpit.handless<0;}   // a VR controller, once since the game began
    // None so far: the hands go by the player's gamepad, and nobody but them asks what the game reads from it.
    bool padWanted() const {return cockpit.handless>=noHand;}
    // The cabin has no power, by REBOOT: the game gets nothing of the player but what opens its menu (menuinput::rest). Not in a
    // menu, in a film, in the game's own view or while the mission waits for an answer: there the player has his hands.
    // The same before the start of a sortie, and while the picture comes back after a shutdown. Not while a tutorial window is seen: it
    // is closed with a button.
    bool powerless() const {
        return cockpit.ready() && (cockpit.cut.on || (playing && unstarted() && cockpit.damageState()!=2)) && !(cockpit.covered && windowShown) &&
               !cockpit.plain && !cockpit.cinema && !riding && !gameMenu && !questioned();
    }
    // The window that nobody sees yet: what would close it is not for the game (menuinput::rest), and asks for its sight instead.
    bool windowWaits() const {return cockpit.covered && !windowShown && (cockpit.cut.on || unstarted());}
    void showWindow(){
        if(!windowWaits()) return;
        windowShown=true;
        LOGI("Tutorial window in the dark cabin: asked for, seen from now on");
    }
    // The squad is not all there yet: neither AC moves nor shoots, with the power on, in the game's own view and on the monitor as well.
    // Where the player has his hands for something else, a menu, a film, a window or an answer, nothing of that is held back.
    bool awaits() const {
        return starthold::waits() && !cockpit.cinema && !riding && !gameMenu && !questioned() && !(cockpit.covered && windowShown);
    }
    bool unstarted() const {return cockpit.starting() && (sortieCabin || cockpit.rebooting);}
    // Nothing the AC attacks with answers, whichever device asks (weapon_hold.hpp). Shot down as well: there the game needs its buttons
    // for its own words, and so only this says no.
    bool disarmed() const {return cockpit.ready() && !cockpit.plain && (cockpit.cut.on || unstarted() || cockpit.damageState()==2);}
    // A and Z are the cabin's here (startPresses()): nobody else has to look for them.
    bool startsByPress() const {return pressSeen && GetTickCount64()-pressSeen<500;}
    // Shot down, asked for by a press, and the hands have not got to the starter.
    bool restartOverdue() const {return startPress.overdue(desktop::StartPress::Wait::restart);}
    // A map is loaded or taken down: the mission is over, or begins anew. Step::sortie comes with the next one only, and the garage
    // and its menus are before it.
    void leaves(){if(!begun){cockpit.leaveCut();sortieCabin=playing=false;}}
    // The cabin is dark, and nothing of its monitor is there yet. Not where the game is seen without a cabin.
    bool unlit() const {return cockpit.ready() && !cockpit.plain && cockpit.unlit();}
    unsigned coldStarts() const {return cockpit.coldStarts;}
    unsigned powerUps() const {return cockpit.powerUps;}  // by the starter button, since this display began
    // "SKIP: HOST ONLY" (coop_skip.hpp).
    void skipNote(bool on){skipShown=on;}
};
}
