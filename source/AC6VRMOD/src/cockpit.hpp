#pragma once
#include "stereo.hpp"
#include "controls.hpp"
#include "pilot.hpp"
#include "arm_trace_controls.hpp"
#include "arm_trace_session.hpp"
#include "suit_texture.hpp"
#include "ignition.hpp"
#include "cabin_eject.hpp"
#include "seat_home.hpp"
#include "body_choice.hpp"
#include "cabin_emergency.hpp"
#include "panel_reboot.hpp"
#include "cabin_ride.hpp"
#include "monitor_glitch.hpp"
#include "monitor_turn.hpp"
#include "coop_restart_hands.hpp"
#include "aux_switches.hpp"
#include "ally_lock.hpp"
#include "ally_button.hpp"
#include "ally_notice.hpp"
#include "coop_line.hpp"
#include "option_pad.hpp"
#include "option_words.hpp"
#include "view_choice.hpp"
#include "panel_buttons.hpp"
#include "panel_print.hpp"
#include "pitch_lever.hpp"
#include "grip_pick.hpp"
#include "stick_keys.hpp"
#include "finger_point.hpp"
#include "deck_pick.hpp"
#include "lever_detach.hpp"
#include "detach_words.hpp"
#include "stick_leave.hpp"
#include "voice_panel.hpp"
#include "master_lever.hpp"
#include "display_switch.hpp"
#include "sense_switches.hpp"
#include "switch_magnet.hpp"
#include "switch_near.hpp"
#include "hand_stop.hpp"
#include "switch_feel.hpp"
#include "core_cover.hpp"
#include "cinema.hpp"
#include "marker_overlay.hpp"
#include "cockpit_spark_pass.hpp"
#include "part_fade_pass.hpp"
#include "scene_light.hpp"
#include "night_lamp.hpp"
#include "stick.hpp"
#include "cabin_edges.hpp"
#include "cabin_short.hpp"
#include "seat_veil.hpp"
#include "dark_eye.hpp"
#include "boot_picture.hpp"
#include "cockpit_near.hpp"
#include <functional>
#include "ac6_blit.h"
#ifdef AC6VR_PANEL_LAYERS_TEST
#include "panel_layers_test.hpp"
#endif
#include <wrl/client.h>
#include <string>
#include <vector>
#include <fstream>

namespace ac6 {
class Cockpit {
    friend class Display;
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    struct Map {
        Ptr<ID3D12Resource> texture,upload;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT levels[13]{};
        UINT count{};
    } maps[3];
    bool sharp{};            // the pictures at their full size and what goes with them (cabin_sharp.hpp)
    unsigned mapAge{};
    Ptr<ID3D12DescriptorHeap> srv,dsv;
    Ptr<ID3D12Resource> depth,vertices;
    // The window beside the headset, seen from between the eyes, moves the cabin by its depth in both of them (window_mirror.hpp).
    bool depthForWindow{};               // before open() or fit(): the right eye gets a depth of its own
    Ptr<ID3D12Resource> depthRight;
    XrTime depthAt[2]{};                 // the pair whose cabin is in it
    ID3D12Resource* depthOf(int eye) const {return eye==1 && depthRight?depthRight.Get():depth.Get();}
    Ptr<ID3D12Resource> glove;
    unsigned gloveCount{};
    Ptr<ID3D12Resource> suit,joints;
    unsigned suitCount{};
    bool suitCloth{},ownParts{}; // the short shaders fit: the suit carries its cloth, the panels nothing of the suit or the monitor
    Pilot pilot{};
    GlovePose poses[2];
    Ptr<ID3D12PipelineState> pipeline,exposure,earlier[2]; // earlier: monitorTurn
    CabinShort brief;                                      // the same while the AC runs
    SeatVeil veil;                                         // the back of the seat close to the eyes under PITCH LOCK
    Ptr<ID3D12PipelineState> seatDepth;                    // of that the depth, before its colours
    Ptr<ID3D12Resource> seatOnly;                          // and its triangles
    unsigned seatOnlyCount{};
    Ptr<ID3D12Resource> fullscreen;
    SuitTexture fabric;
    bool switchesMapped{};
    unsigned shellCount{};
    std::optional<CinemaFrame> frameMask;
    bool deck{};
    // Match draw(): PLT02 includes its own hands. PLT01 still needs GLV02.
    bool handModelVisible() const {
        return hasGloves() || (showPilot && hasPilot() && pilot.nativeHands);
    }
    XrTime lastCabin{};
    float scanPhase{};
    bool startup{};
    Ptr<ID3D12RootSignature> signature;
    unsigned count{},increment{};
    ID3D12Device* device{};
    ID3D12Resource* currentHud{};
    ID3D12Resource* gaugeHud{};   // what the instruments show: that, or in a cutscene the last one before it
    KeptHud kept;
#ifdef AC6VR_PANEL_LAYERS_TEST
    PanelLayersTest commandPanel;
#endif
    MarkerPass markers;
    SparkPass sparkPass;
    PartFadePass partFade;             // OWN HEAD, OWN ARMS, OWN LEGS: the band over what goes or comes
    partfade::Fade::Step fadeStep;     // of the eye that is drawn
    XrTime writtenAt{};                // the camera write of this pair
    unsigned fadeTold{};
    AllyNotice allyNotice;
    AllyStand allyStand;
    CoopLine coopLine;
    bool deskMapped{};        // the three keys before the right stick
    bool optionsMapped{};     // the nine caps are where the stock cabin has them
    bool buttonsMapped{};     // and MUTE and SYSTEM at the left
    bool masterMapped{};      // and the lever of the volume of everything
    bool glassMapped{};       // and the button DISPLAY below the centre display
    std::vector<Vec> displayAt;     // the corners of that display
    bool pitchMapped{};       // and the lever PITCH LOCK
    bool senseMapped{};       // and the levers SENS before the sticks
    DXGI_FORMAT markerFormat{};
    unsigned markerEye{};
    bool uploaded=false;
    // The meshes are read for both eyes in every frame: 18 to 30 MB over the bus from where they were loaded. The first
    // picture copies them to the card's own memory. A mesh that finds no room there stays where it is.
    struct Move { Ptr<ID3D12Resource> from,to; int mesh{}; };
    std::vector<Move> moves,moved;
    Ptr<ID3D12Resource>& mesh(int i){return i==0?vertices:i==1?suit:i==2?glove:stick.mesh;}
    void keepOnCard(ID3D12Device*);
    bool quick=true; // AC6VR_CABIN_QUICK=0: meshes and drawing order as they were until 41t
    float view[60]{};
    // Cabin state for both stages, after the pilot palette in the b1 buffer:
    // REBOOT panel, emergency feed, ejection ring, seat shift, spark light.
    // The last four: the disturbed picture and the seams (monitor.hpp).
    // Then the light of the game's picture (scene_light.hpp): how much of it, the light of the centre display.
    // Then the seat against the AC: the sine of its tilt; [42] the same for the
    // cover of the neck, 0 while the head goes with the seat.
    // [44] the lid of the legs in seat space and the radius of its patch, 0 none.
    // [48] the middle of the wearer's head, the same for both eyes (night_lamp.hpp).
    // [68] [72] the ends of the holders of the shoulder weapons, left and right, and the radius of their patch, 0 none.
    // [108] squad standby, [109] four purge indicators, [110] free palm cupping, left and right. [111] how much of the back of the seat goes, 0 without PITCH LOCK (seat_veil.hpp).
    float cabinState[116]{};
    SceneLight sceneLight;
    NightLamp nightLamp;                // the light of the cabin until the power is on
    void gloveConstants(float* to,int hand) const;
    StickMount stick;                   // the control sticks, when they are a model of their own
    CabinEdges edges;
    BootPicture boot;                   // the monitor while it comes on, and nothing after that
    CockpitNear cabinNear;              // the shade of what is close, worked out beforehand
    ervr::BlitParams::Staged gamePicture{}; // of the eye that is being drawn, set by the blitter before draw()
    const Eye* pictureEye{};
    float displayLight[3]{};            // eased: the display changes its colour in one step
    XrTime displayTime{};
    UINT64 eyeSize[2]{};
    bool eyesAlike{true};
    void light(ID3D12GraphicsCommandList*,int slot);
    // The stock seat, its lever and its ejection ring (SeatMount).
    bool seatMapped{};
    // A confirmed recovery replays the power-up even without startup.
    bool rebooting{};
    // Emergency feed: one copy of the current eye's world image, sampled as t5.
    Ptr<ID3D12Resource> worldCopy;
    D3D12_RESOURCE_STATES worldState{};
    ID3D12Resource* currentWorld{};
    bool worldRefused{};
    bool reserveWorld();
    bool copyWorld(ID3D12GraphicsCommandList*,const D3D12_BOX* leave=nullptr);
    void copyPart(ID3D12GraphicsCommandList*,const D3D12_BOX&);
    std::optional<D3D12_BOX> copyGlass(ID3D12GraphicsCommandList*);
    void fadeParts(ID3D12GraphicsCommandList*,D3D12_CPU_DESCRIPTOR_HANDLE rtv,int slot);
    float starterLight() const;
    // What the hands hold is not for the game (Display::pad), until the picture stands again.
    void handsRest_(bool on){[on](auto& c){if constexpr(requires{c.handsRest;}) c.handsRest=on;}(*this);}
    void restartCabin(){
        // Black once (EmergencyCamera::rebootBlack), then the short power-up. All switches are up by then, but for a start that
        // no hand has asked for: then the AC puts them up itself.
        ignition.raise();
        // Inputs are already released: the shutdown blocked every control.
        if(exposure && switchesMapped){
            ignition.reboot();
            rebooting=true;
        } else {
            ignition.running();
            rebooting=false;
        }
    }
    bool loadMap(ID3D12Device*,std::ifstream&,int,bool fine=false);
    bool shaders(ID3D12Device*,DXGI_FORMAT);
    // The picture with the first copy of the meshes was never submitted: copy them again with the next one.
    void resend();
    void draw(ID3D12GraphicsCommandList*,D3D12_CPU_DESCRIPTOR_HANDLE,int slot);
public:
#ifdef AC6VR_PANEL_LAYERS_TEST
    // Submit once after track and before either eye. No fallback to flat sampling.
    bool setPanelReplay(const PanelReplay& a){
        return ready() && !cinema && !starting() && damageState()!=2 &&
               !referenceObjective && a.time==lastCabin && commandPanel.submit(device,a);
    }
#endif
    bool open(ID3D12Device*,unsigned width,unsigned height,DXGI_FORMAT,const std::wstring& file,
              const wchar_t* gloveFile=nullptr);
    // The cabin's own depth for pictures of this size. After open(): once the GPU is done with the last frame.
    bool fit(unsigned width,unsigned height);
    // The depth of the cabin as it was drawn into this eye for `time`, in DEPTH_WRITE; none where no cabin was drawn, or where one depth serves both eyes.
    ID3D12Resource* depthSeen(int eye,XrTime time) const {
        return depthRight && eye>=0 && eye<2 && time && depthAt[eye]==time?depthOf(eye):nullptr;
    }
    // `world` is this eye's swapchain image (RENDER_TARGET during the overlay).
    // It is only copied for the emergency camera of a shut-down AC and while
    // a heavy hit disturbs the monitor.
    void bind(ervr::BlitParams&,const Eye&,ID3D12Resource* hud=nullptr,int index=0,
              ID3D12Resource* world=nullptr);
    // After track(), before the first eye bind(). The separate, immutable
    // marker atlas must already be in PIXEL_SHADER_RESOURCE state.
    bool setMarkers(XrTime time,const MarkerFrame& frame,ID3D12Resource* atlas){
        return ready() && !cinema && !starting() && damageState()!=2 &&
               markers.set(device,markerFormat,time,frame,atlas);
    }
    bool setHudMarkers(const MarkerFrame& frame,ID3D12Resource* atlas,MarkerHud hud,
                       std::span<const MarkerInk> ink,ID3D12Resource* upload=nullptr){
        return ready() && !cinema && !starting() && damageState()!=2 &&
               markers.setFromHud(device,markerFormat,frame,atlas,hud,ink,upload);
    }
    bool suppressHudMarkers(ID3D12GraphicsCommandList* list,ID3D12Resource* quad,
                            D3D12_CPU_DESCRIPTOR_HANDLE rtv,MarkerHud hud){
        return markers.suppressFlat(list,quad,rtv,hud);
    }
    // What is drawn on the display: after the world and the signs in it, before the cabin, which hides it as it hides the
    // world (hud_glass.hpp). `row`: the display of this core, of MonitorSeams. For the eye that is copied next.
    struct OnDisplay {
        void* context{};
        void (*call)(void*,ID3D12GraphicsCommandList*,D3D12_CPU_DESCRIPTOR_HANDLE,int slot,unsigned row) noexcept{};
    } onDisplay;
    bool ready() const {return pipeline!=nullptr;}
    bool hasGloves() const {return gloveCount!=0;}
    bool textured() const {return fabric.texture!=nullptr;}
    bool hasPilot() const {return suitCount!=0;}
    bool newSticks() const {return stick.ready();}
    bool hasInstruments(ID3D12Resource* hud) const {
#ifdef AC6VR_PANEL_LAYERS_TEST
        // Display::blitImage uses this predicate to authorize rectangular clears.
        (void)hud;
        return false;
#else
        return hud && hud==currentHud && !plain && !cinema && !starting() && damageState()!=2;
#endif
    }
    bool showPilot{};
    bool cinema{};
    bool plain{};    // the game's own view (view_mode.hpp), set by look(): there is no cabin
    unsigned damage{}; // Diagnostic preview only. No inferred game state.
    unsigned liveDamage{};
    // The outside picture after a heavy hit (CabinDamage), once per stereo
    // pair. The cabin and its instruments are never disturbed.
    MonitorGlitch glitch{};
    MonitorSettings monitorSettings{};
    MonitorTurn monitorTurn;  // for measurements
    unsigned seamCore{};      // the last core seen, for the seams of the monitor
    unsigned seamStyle{~0u};  // what the sparks overhead follow
    bool inputPaused{};
    CabinRide ride;
    bool shutdownBackdrop{}; // only for a shutdown pass actually drawn for the left eye
    bool outsideHidden{}; // the monitor of the left eye has just been drawn black in every pixel (dark_eye.hpp)
    bool covered{};      // a tutorial window lies over the gauges of the game's HUD: the instruments keep what they had (KeptHud)
    PageHold pageHold;   // the same while the game's pause is up
    void forgetHud(){kept.forget();} // another sortie, another AC
    // The cable discharge at the seams. Ready only with its pictures and the
    // stock cabin; CabinDamage triggers it through `original`, which is given
    // the untouched AC6CAB03 vertices once while the mesh is opened.
    SparkFx sparks;
    unsigned heardCracks{};   // of SparkFx::cracks
    bool slept{};            // no track() since the cabin was left for the game's own view
    unsigned heardClicks[2]{};  // of SwitchFeel::click
    unsigned heardUps[2]{};     // of SwitchFeel::undo
    std::function<void(std::span<const PurgeMount::Vertex>)> original;
    unsigned damageState() const {
        // A confirmed recovery keeps the monitor black for a moment first.
        if(emergency.phase==EmergencyCamera::Phase::Reboot) return 2;
        // Without power nothing warns of a low AP.
        if(cut.on) return liveDamage==2 || damage==2?2:0;
        return liveDamage?liveDamage:damage;
    }
    // REBOOT STANDBY of the local shutdown, from the coop layer. Display and
    // lamp only: the host authorises the restart with its own copy.
    struct Reboot {
        bool active{},ready{},queued{};
        float progress{}; // 0..1
        float press{};    // starter stroke of the restart hands, 0..1
        bool lost{};      // the whole squad is down: dark until the next world (CoopAir::Cabin)
        bool obeys{};     // and the host chooses what comes: no menu of the game is seen or opened here
    } reboot{};
    RebootPanel rebootPanel{};
    int rebootWords{};        // RebootPanel::Shown
    bool taken{},revived{};   // the co-op took the restart on; this start is that one
    EjectHandle eject{};
    // Stepped from the live shutdown (liveDamage) only. The diagnostic
    // `damage` preview keeps its immediate black monitor.
    EmergencyCamera emergency{};
    PowerCut cut{};     // REBOOT, the pilot's own: neither of the two above knows of it
    bool alone{};   // no squad: nobody comes to help, and the game ends the mission
    std::int64_t radioGone{};  // how long the voice has been down already, when it did not begin with the cabin (CabinVoice::ahead)
    bool hasShade() const {return cabinNear.ready();}       // cockpit.ac6near is there and belongs to this cabin
    bool hasEject() const {return seatMapped;}
    bool hasDeskKeys() const {return deskMapped;}
    // The lever beside the seat. Stepped by Display::start before the camera;
    // `home` is the shift inside the pair that is being drawn.
    SeatHome seat{};
    Vec home{};
    bool seatLever() const {
        return seatMapped && handModelVisible() && !plain && !cinema && damageState()!=2;
    }
    std::optional<CoreCover> cover;
    bool socketsVisible() const {
#ifdef AC6VR_SIMULATED_XR
        if(hideSockets) return false;
#endif
        return !plain && !cinema && cover && cover->valid();
    }
    armtrace::Panel armPanel;
    armtrace::Trace armFilter;
    armtrace::Rigs armRigs{};
    armtrace::Frame armPose{};
    bool traceSession{};
    bool traceBoundary{}; // drop the old pad publication for one stereo pair
    armtrace::Session previousTrace,lastTrace;   // lastTrace: the last one there was
    void useTrace(const armtrace::Session& session,XrTime time){
        const bool next=session.current(time) && switchesMapped;
        // A lost picture is no boundary, sticks and AUTO go on (addon.cpp keeps the pad for it): only ARM TRACE wants a fresh push.
        const bool goesOn=next && session.continues(lastTrace);
        traceBoundary=traceSession!=next || (next && !session.matches(previousTrace) && !(goesOn && !armPanel.mask()));
        // Neither a partial push nor an automatic scan belongs
        // to a different sortie, local AC or arm rig. Require a fresh grip.
        if(traceBoundary){
            const Levers held=levers;
            const bool flies=goesOn && !armPanel.mask();
            // None at all (a cutscene from the seat) is not another one: AUTO only rests, as the pilot left it.
            clearInput(!next || goesOn);
            if(next) armPanel.reset();
            // Going down takes nobody's hand off the stick (track). Nor does the same sortie that is there again, some pictures after the
            // cabin, when the headset was lost for longer: the sticks are live by then (Display::autoArm).
            if(damageState()==2 || flies) levers=held;
            else levers.keepEarly(held);        // nor does the power that comes on
        }
        if(next) lastTrace=session;
        traceSession=next;
        previousTrace=traceSession?session:armtrace::Session{};
        armRigs=previousTrace.rigs();
    }
    AuxSwitches aux{};
    // Visual memory, never fed into the command bus. Menu, tracking and
    // controller changes reset contact, not the position of these rockers.
    unsigned purged{};
    AllyButton ally{};
    AllyTrial allyTrial{};
    allylock::View allyView{};      // the switch and the last alert, once for both eyes
    ScanPanel scan{};
    VoicePanel voice{};
    SwitchMagnet magnet{};
    PanelGuide guide[2]{};
    FingerTouch touch[2]{};     // the button that the finger of each hand is on, for the hand that is drawn
    CapUp capUp[2];             // what it has pushed will come up again there
    Rot tiltWas{0,0,0,1};       // Pair::tilt of the last picture
    Vec swayOf[2][2]{};         // of each hand in this one: its own way, and what the cabin has gone past it (CabinSway)
    std::optional<Vec> heldWas[2],heldNow[2];       // HandStop::held of a hand that points, in the last picture and in this one
    Vec handWas[2]{};           // the real hands in the last picture, and whether there were any
    bool handThere[2]{};
    HandStop handStop{};    // the free hand in the picture stays in front of the panels
    Vec heldOff[2]{};          // and so far from the real one its fingertip is held off: the switches have it there (HandStop::held)
    SwitchFeel feel{};      // what the hands feel of this pair: Display sends it
    bool restartAsked{};
    int seatHand=-1,pitchHand=-1;
    // The AC is off by the pilot's own key, until it has started again (BACKLOG 145): nothing that the hands do goes to the game but the menu.
    // Set by the flow of the reboot.
    bool handsRest{};
    // The squad is not all there yet (start_hold.hpp): the starter is not answered and its lamp stays out, whoever asks for it. The other
    // lamps say it as well (startLamp). Everything else in the cabin works.
    bool awaited{};
    float gathered=1;       // 0 as long as that is so, 1 a moment after it
    bool restHeld{};       // a test holds it, without the flow (Display::simulatedRest)
    // The pilot's own hands are there, and the game has them (Display::copy): SYSTEM and the seat ring answer in the dark, too.
    bool systemMay{};
    // The cabin has the AC in no other way: before the start and while the picture comes up, and from a shutdown until after it.
    bool outOfAction() const {return starting() || inputPaused || damageState()==2;}
    StickKeys stickKeys;                // the keys before the right stick: no finger that only passes
    StickLeave stickLeave;              // a hand that means a switch, or has opened, though its fingers say otherwise
    FingerPoint fingerPoint;            // a free hand in front of a panel points by itself
    GripPick gripPick;                  // which hand has the lever PITCH LOCK, and what it leaves to that
    Ignition ignition{};
    unsigned powerUps{};      // by the starter button: how often the start sound has begun
    unsigned coldStarts{};    // those of them that were no REBOOT and no recovery
    OptionPad optionPad;      // the nine buttons at the right
    bool tagPressed{},tagLit{};         // ALLY TAG: until it is taken, and from the setting (Display::optionPress)
    bool detachPressed{},detachLit{};   // and LEVER DETACH
    OptionSay optionSay;      // and what one of them has changed
    PanelButtons panelButtons;  // MUTE, SYSTEM and REBOOT on the left panel
    MasterLever master{};       // and the volume of everything, right of COM: how it stands, in every place of the game
    bool hasMaster() const {return masterMapped;}
    DisplaySwitch displaySwitch{};      // DISPLAY: whether the outside shows through the centre display, and how much of it does now
    DisplayGlass glass{};
    bool hasDisplaySwitch() const {return glassMapped;}
    PitchLever pitchLever{};    // PITCH LOCK, the lever at the right: it stands as the setting does
    SenseSwitches sense{};      // SENS, four levers before each stick: as the two settings stand
    DeckLever deckLever{};      // LEVER POSITION SETTING, the lever at the lower left: over, the two side decks can be moved
    DeckPick deckPick{};        // which hand has it
    LeverDetach detach{};       // the sticks on the gloves (160). Whoever asks whether a hand has its stick asks here as well
    DeckSlide decks{};          // and where they stand
    bool deckMapped{};
    int deckHand=-1;
    // The AC gets nothing from the hands meanwhile.
    bool adjusting() const {return deckLever.on;}
    // A lever that is nearer to this hand than the stick is, or in it.
    bool leverHas(const HandInput& h,int i,const Stands& at) const {return gripPick.has(h,i,at) || deckPick.has(h,i,at,decks);}
    GloveWay way[2];            // of the drawn gloves, to what they hold and back, under a cabin that leans
    void sayDecks(bool japanese){
        optionSay.stand(adjusting()?L"LEVER POSITION SETTING":L"",L"MOVE LEVER");
        if(adjusting() && japanese) optionSay.say(L"LEVER POSITION SETTING",L"MOVE LEVER",L"握って左右へ");
    }
    // What LEVER DETACH wants done, or has seen done. While the decks are being moved the display is theirs.
    detachwords::Teller detachTold{};
    // True: it is off again before a stick has come off. That is said as of every other setting.
    bool sayDetach(bool japanese){
        if(adjusting()){detachTold.now={};return false;}
        const auto was=detachTold.said;
        if(detachTold.step(detach.say(),detach.missing(),detach.out(0) && detach.out(1),writtenDetach,japanese)) optionSay.stand(detachTold.now.code,detachTold.now.what);
        return detachTold.said==LeverDetach::Say::Off && was!=detachTold.said;
    }
    XrTime writtenDetach{};
    void clearInput(bool keepTrace=false){
        markers.begin(0);
#ifdef AC6VR_PANEL_LAYERS_TEST
        commandPanel.begin(0);
#endif
        // Recentring or changing grip style cancels contacts, but must
        // not silently re-enable weapons within a valid noncombat session.
        armPanel.reset(keepTrace && traceSession);armFilter.reset();armPose={};
        voice.release();
        touch[0]=touch[1]={};
        levers.clear();
        eject.cancel();
        seat.cancel();
        gripPick.cancel();
        deckPick.cancel();
        aux.reset();
        ally.release();
        optionPad.release();
        panelButtons.release();
        master.release();
        displaySwitch.release();
        sense.release();
        if(keepTrace) scan.rest(); else scan.reset();
        ignition.release();
        lastCabin=0;
    }
    bool menuUp{};      // a menu of the game is open: the switches of the desk rest, as they do in the squad's pause
    // Seconds in the cabin of this sortie as long as no controller has been seen since the game began, else -1 for good.
    // With a gamepad alone the pilot's own hands follow that (Display::padHands).
    float handless{};
    // Another sortie: nothing of the last one goes on, also not a shutdown that the load has cut off.
    void sortie(){
        purged=0;
        if(handless>0) handless=0;
        const bool dark=emergency.dark() || rebooting;
        endCut();
        emergency.reset();
        liveDamage=0;
        deckLever.reset();          // the decks stay where they are, locked
        detach.begin(detach.want);  // the sticks are on their mounts
        rebooting=revived=taken=false;
        scan.reset();
        if(dark) ignition.running();
        allylock::board().off();
    }
    // From one view to the other. The cabin comes back with its power on, whatever went on without it.
    void look(bool normal){
        plain=normal;
        damage=0;
        rebooting=false;
        revived=false;
        endCut();
        // An AC that is down stays down: the emergency camera is what the pilot comes back to. On a monitor nothing steps the clock
        // of a shutdown in the game's own view: who was put up again meanwhile comes back to an ordinary cabin.
        if(!normal && slept && !reboot.active && !reboot.lost) emergency.reset();
        slept=normal;
        if(!emergency.dark()) ignition.running();
        clearInput();
    }
    // The pilot has left the cabin: its sounds end at once (cockpit.cpp).
    void hush();
    bool ignitionEnabled() const {return startup;}
    bool starting() const {return (startup || rebooting) && ignition.reveal<1;}
    // Never started yet: nothing of the monitor is there (start_voice.hpp). Not after REBOOT or a shutdown.
    bool unlit() const {return starting() && !rebooting && !(ignition.powered && ignition.light>0);}
    // The power goes off in the middle of a sortie, and comes back by the starter alone (PowerCut). For the rest of the cabin it is
    // as before a start: starting() is true, so nothing that needs power works, and whoever comes back to it finds it so.
    void cutPower(){
        cut.begin(lastCabin);
        ignition.cut();
        rebooting=true;
        revived=false;
        allylock::board().off();        // as at a shutdown
    }
    void endCut(){cut.end();handsRest_(false);}
    // The hands that ask for the restart of an AC that is down, as the pictures had them: held off by the cabin, and the finger that lies on its trigger bent (BACKLOG 237).
    void asSeen(RestartHands& pair) const {
        for(int i=0;i<2;++i) if(auto& h=pair.hands[i];!h.unseen){
            h.basis.position=plus(h.basis.position,heldOff[i]);
            if(fingerPoint.bend[i]>=0) h.index=fingerPoint.bend[i];
        }
    }
    // Not to be started any more, or by nobody: the cabin is up, as if REBOOT had not been pressed.
    void leaveCut(){
        if(!cut.on) return;
        endCut();
        rebooting=revived=false;
        ignition.running();
    }
    // The lamp over a start-up switch that needs no word of a shutdown or of REBOOT: 1 green, else red (cabinState[20..27], below 0 as
    // bright as that). While the squad is awaited there is next to no red before the start, and with the power on nothing but red.
    static constexpr float faint=-.06f;
    float startLamp(int k,bool cold) const {
        const bool up=ignition.travel[k]>=1;
        if(!cold) return awaited?-.36f:up?1.f:ignition.hover[k]?.85f:.22f;
        if(up || gathered>=1) return up?1.f:ignition.hover[k]?.85f:.22f;
        return faint+(-.5f-faint)*gathered;
    }
    // The starter without a hand: a button of the gamepad, or a key (Display::padHands). Down while the bar fills it does not count.
    void starterKey(bool down){
        if(!cut.key(down,!awaited && !ignition.powered && !menuUp && !ride.on && !cinema && !plain && damageState()!=2)) return;
        ignition.powered=true;
        revived=true;
    }
    // The cold start for a player who has asked for it by a press, when the hands did not get to the switches (Display::startPresses).
    // Nothing else may call it: a cabin never starts by itself.
    void startWithoutHands(){
        if(!starting() || ignition.powered || cut.on || awaited || damageState()==2) return;
        ignition.raise();
        ignition.powered=true;
    }
    void enableIgnition(bool on){
        if(cut.on){endCut();rebooting=false;}
        startup=on && handModelVisible() && switchesMapped && exposure;
        // Without the procedure the cabin is up: switches on, lamps green.
        if(!startup) ignition.running();
        else ignition.reset();
        clearInput();
    }
    // The lamp over that switch as the last picture has it (cabinState[20..27]), for tests.
    float lampDrawn(int k) const {return cabinState[20+k];}
    // After track(): the tip of the forefinger as it is drawn (previewFinger is for tests alone).
    Vec drawnFinger(int side) const {return Ignition::fingertip(poses[side],side);}
#ifdef AC6VR_SIMULATED_XR
    bool hideCabin{},hideSockets{};
    bool referenceObjective{}; // Explicit UI.dds fixture only.
    bool layout{},parallelView{},omitSeat{};
    // Preview fixtures (tests/cabin_preview.cpp): the display time that
    // track() would set, and arm-trace switches selected without a hand.
    void previewTime(XrTime t){lastCabin=t;scanPhase=float(t%3000000000LL)/3000000000.f;}
    unsigned previewTrace{};
    void previewPose(const GlovePose (&hands)[2],const Pair& pair){
        for(int i=0;i<2;++i) poses[i]=hands[i];
        pilot.update(pair,poses);
    }
    Vec previewFinger(int side) const {return Ignition::fingertip(poses[side],side);}
    void isolateSwitch(unsigned slot,float amount){
        // Inspect mechanical travel without a glove covering the cap.
        poses[0]=poses[1]={};
        ignition.reset();
        aux.reset();
        if(slot<Ignition::Count) ignition.travel[slot]=amount;
        else aux.preview(PurgeMount::slots[slot-Ignition::Count],amount);
    }
#endif
    // The finger of this hand is at one of the switches of the start, or on the way to it: nearer to it than the hand is to
    // its stick. A hand that takes hold of the right stick from above has its finger over the switches behind, too.
    static constexpr float switchReach=.09f;
    static bool atSwitch(const HandInput& h,const Stands& at_,int i,const DeckSlide& decks={}){
        GlovePose g;
        g.update(h,at_.seen);
        if(!g.visible) return false;
        g.index=GlovePose::pointing(h,g.index);     // also with a finger that rests on the trigger
        const Vec tip=Ignition::fingertip(g,i),gap=minus(at_.hand(h,i,decks.off[i]),plus(grips[i],{decks.off[i],0,0}));
        const float away=dot(gap,gap);
        for(const Vec at:Ignition::buttons){
            const Vec d=minus(tip,plus(at,{decks.at(at),0,0}));
            if(dot(d,d)<std::min(switchReach*switchReach,away)) return true;
        }
        return false;
    }
    void track(const HandInput (&felt)[2],const Pair& pair,bool armed=false){
        bodysize::follow();
        HandInput hands[2]{felt[0],felt[1]};
        feel.begin(pair.time);
        veil.follow(pair.tilt,plus(eyePoint,scale(plus(pair.eye[0].cabin.position,pair.eye[1].cabin.position),.5f)));
        markers.begin(pair.time);
#ifdef AC6VR_PANEL_LAYERS_TEST
        commandPanel.begin(pair.time);
#endif
        // Use the display time once per stereo pair. Reduce before converting
        // to float so long sessions cannot lose frame precision.
        scanPhase=float(pair.time%3000000000LL)/3000000000.f;
        levers.shift(minus(pair.home,home));
        home=pair.home;
        // `anchor`: the cabin as it is drawn, for everything that hangs in it and every hand that reaches for it. `stands.level`: for what a hand does with what it holds.
        const Stands stands{pair};
        const XrPosef& anchor=stands.seen;
        cover.reset();
        if(!cinema && pair.lining){
            cover=CoreCover{*pair.lining};
            cover->shown=1/pair.eye[0].units;
        }
        if(cinema){
            frameMask=projectCinema(pair,pair.gameBase,pair.opening>0?pair.opening:pair.gameFov,pair.gameAspect,pair.eye[0].units);
            clearInput();
            handsRest_(false);          // the film is the game's: the cabin goes on after it
            return;
        }
        float dt=lastCabin && pair.time>lastCabin?float(pair.time-lastCabin)*1.e-9f:0.f;
        lastCabin=pair.time;
        writtenAt=pair.ticket();
        if(handless>=0) handless+=std::min(dt,.1f);
        coopLine.update(coopnotice::board().view(),pair.time);
        if(emergency.dark() || starting()) optionSay.clear();
        else optionSay.update(pair.time);
        const bool lit=!emergency.dark();
        emergency.step(pair.time,liveDamage==2,alone,reboot.lost);
        if(emergency.phase==EmergencyCamera::Phase::Blackout && emergency.stopped==pair.time) emergency.gone=radioGone;
        slept=false;
        if(emergency.phase==EmergencyCamera::Phase::Blackout) taken=false;
        if(reboot.active) taken=reboot.queued;
        if(emergency.restartEdge) revived=taken;
        // `damage` alone, the preview, has no phases: the display is on at once.
        cut.step(menuUp || ride.on?0:dt);
        rebootWords=cut.on?rebootPanel.step({cut.lit(),true,cut.ready(),false,cut.progress(),true,true},dt):
                    rebootPanel.step({damageState()==2 && (emergency.phase==EmergencyCamera::Phase::Camera || emergency.phase==EmergencyCamera::Phase::Normal),
                                      reboot.active,reboot.ready,reboot.queued,reboot.progress,ignition.ready()},dt);
        if(lit && emergency.dark()){eject.cancel();traceBoundary=true;}     // and what the game has not read yet does not come any more
        // Down: the switches stay up, their lamps go out and come back. The starter is not theirs then (SeatRestart).
        using Phase=EmergencyCamera::Phase;
        const bool stopped=emergency.phase==Phase::Blackout || emergency.phase==Phase::Camera;
        if(emergency.phase==Phase::Blackout && emergency.since==pair.time){
            emergency.unlit=emergency.unlit || (starting() && !ignition.powered);
            // In the middle of its start: that one is over, or no hand could ask for the restart (Display::submittedSeat).
            if(switchesMapped && starting()){
                // running() puts all of them up. Only those that the pilot has put up are: the others wait for him.
                float up[Ignition::switches];
                std::copy_n(ignition.travel,Ignition::switches,up);
                ignition.running();
                std::copy_n(up,Ignition::switches,ignition.travel);
                rebooting=false;
            }
            endCut();
            ignition.trip();
            allylock::board().off();
        }
        gathered=awaited?0.f:std::min(1.f,gathered+dt/.35f);
        ignition.startEnabled=!stopped && !awaited && (!cut.on || cut.ready() && !menuUp && !ride.on);
        ignition.asleep=0;
        for(int k=0;stopped && k<Ignition::switches;++k) if(!emergency.current(k,pair.time)) ignition.asleep|=1u<<k;
        if(emergency.restartEdge) restartCabin();
        if(plain){
            // Only the clocks of a shutdown go on, for the pilot who comes back to the cabin in the middle of one.
            if(emergency.restartEdge) look(true);
            const XrTime now=lastCabin;
            clearInput();
            lastCabin=now;
            handsRest_(false);
            return;
        }
        ride.step(dt,starting() && !ignition.powered);
        if(deck!=armed){
            deck=armed;
            scan.reset();
            aux.reset();
            if(!startup && !stopped && !rebooting) ignition.running();
            else ignition.release();
        }
        // What the sensors of the triggers say, without their flicker near a switch (BACKLOG 237).
        for(int i=0;i<2;++i){
            const bool holds=levers.side[i].latched || seat.owner==i || eject.owner==i || (armPanel.mask()>>i&1) || gripPick.pitch==i || deckPick.hand==i || detach.out(i);
            hands[i].touch=fingerPoint.steady(i,hands[i],anchor,decks,holds,touch[i].on || voice.digit()==i || armPanel.dial.on(i),dt);
        }
        // A hand with its stick on the glove is closed all the time: for what can be gripped it closes when it does so on purpose.
        const HandInput grasping[2]{detach.taking(hands[0],0),detach.taking(hands[1],1)};
        {
            // A hand that closes takes the nearest. What is nearer to PITCH LOCK leaves the stick above it alone; Display::start does
            // the same for the lever of the seat.
            bool other[2];
            for(int i=0;i<2;++i) other[i]=levers.side[i].latched || seat.owner==i || eject.owner==i || (armPanel.mask()>>i&1) || deckPick.hand==i;
            // The whole body is there: the decks stop before its legs. The hands on the sticks have not moved for that.
            if(decks.room(showPilot && hasPilot()?Pilot::deckRoom(bodysize::scale()):DeckSlide::in)) for(auto& s:levers.side) s.recentre();
            gripPick.decks=decks;
            gripPick.angle=pitchLever.angle();
            gripPick.update(grasping,pair.panel,stands,other);
            for(int i=0;i<2;++i) other[i]=levers.side[i].latched || seat.owner==i || eject.owner==i || (armPanel.mask()>>i&1) || gripPick.pitch==i;
            deckPick.angle=deckLever.angle();
            deckPick.update(grasping,pair.panel,stands,other,decks);
            for(int i=0;i<2;++i) if(!levers.side[i].latched && leverHas(hands[i],i,stands)) levers.side[i].clear(true);
        }
        // A deck goes with the hand on its stick. What stands on it knows only the stock cabin: every hand that is over it is taken off
        // by its way, here for the sticks and below for the rest, and drawn with it again before the pilot is (deck_slide.hpp).
        HandInput onDeck[2]{hands[0],hands[1]};
        Vec shown[2]{};     // the same in the cabin as it is drawn
        {
            bool holds[2];
            float x[2];
            for(int i=0;i<2;++i){holds[i]=levers.side[i].latched;x[i]=hands[i].tracked?hands[i].inSeat(stands.level).x:DeckSlide::unknown;}
            if(deckMapped) decks.update(holds,x,adjusting());
            for(int i=0;i<2;++i) onDeck[i].position=plus(onDeck[i].position,rotate(stands.level.orientation,{-decks.off[i],0,0}));
            if(stands.leans()) for(int i=0;i<2;++i) shown[i]=minus(hands[i].inSeat(anchor),{decks.off[i],0,0});
        }
        detach.apart(levers);
        // Down: a closed hand stays on the stick, which moves with it and does nothing (Display::pad). From the restart on every
        // stick wants a fresh grip.
        if(stopped?armPanel.mask()!=0:inputPaused || damageState()==2 || armPanel.mask()) levers.clear();
        else{
            // Before the start the same (BACKLOG 108): Display::pad sends nothing while the cabin is starting. The start-up switches
            // are within reach of a stick, and who points at one has the other fingers closed: that is no grip.
            if((stopped || starting()) && switchesMapped) for(int i=0;i<2;++i)
                if(!levers.side[i].latched && atSwitch(hands[i],stands,i,decks)) levers.side[i].clear(true);
            // In flight a finger that comes for one of the keys right before the right stick does not take that.
            if(!stopped && !starting() && deskMapped && !levers.side[1].latched && DeskKeys::meant(hands[1],stands,decks.off[1])) levers.side[1].clear(true);
            for(int i=0;i<2;++i)
                if(stickLeave.update(i,levers.side[i],hands[i],stands,levers.toggle,stopped || starting(),switchesMapped,dt,decks)) levers.side[i].clear(true);
            levers.update(onDeck,pair,stands.leans()?shown:nullptr);
            if(adjusting()) for(auto& stick:levers.side) stick.recentre();     // upright, wherever the hand takes the deck
        }
        levers.early(starting(),handsRest,dt);
        detach.mount(levers,hands,stands,decks.off,!stopped && !starting() && damageState()!=2,deck && !handsRest && !inputPaused && !menuUp,pair.time);
        levers.ease(dt);
        float slid[2]{};
        for(int i=0;i<2;++i){
            poses[i].update(hands[i],anchor);
            if(levers.side[i].latched && !poses[i].visible) poses[i].unseen(hands[i]);
            if(levers.side[i].latched) poses[i].onHandle(i,levers.side[i].lean(),hands[i].click,levers.side[i].turn());
            else if(seat.owner==i) seat.hold(poses[i]);
            else if(gripPick.pitch==i) PitchGrip::hold(poses[i],i,pitchLever.angle());
            else if(deckPick.hand==i) DeckPick::hold(poses[i],i,deckLever.tip());
            else if(poses[i].visible){slid[i]=decks.at(Ignition::fingertip(poses[i],i));poses[i].basis.position.x-=slid[i];}
            if(levers.side[i].latched) slid[i]=decks.off[i];        // onHandle() has put it on the stick of the stock cabin
            // Closed round the stick on its palm, the forefinger on the trigger.
            if(detach.out(i) && poses[i].visible && seat.owner!=i && gripPick.pitch!=i && deckPick.hand!=i){poses[i].grip=1;poses[i].index=.691f+.05f*poses[i].actuator[2];}
            poses[i].close(levers.side[i].latched || detach.out(i) || seat.owner==i || gripPick.pitch==i || deckPick.hand==i,dt);
            if(detach.out(i)) poses[i].grip=2;      // no thumb of a free hand, and no palm: until onGlove() below
            fingerPoint.loose[i]=detach.out(i) && !detach.side[i].grip.takes && !detach.shoots(hands[i],i);
            fingerPoint.gloves=!(showPilot && hasPilot() && pilot.nativeHands);
            {
                const int has=levers.side[i].latched?1:seat.owner==i?2:gripPick.pitch==i?3:deckPick.hand==i?4:detach.out(i)?5:0;
                GlovePose own;
                own.update(hands[i],anchor);
                // Until the glove is where the hand is, that one works nothing: nobody sees it there yet.
                if(way[i].step(poses[i],slid[i],has,own,stands.leans(),dt) && (!has || has==5)) poses[i].actuator[3]=1;
            }
            fingerPoint.update(i,poses[i],hands[i],stands,!levers.side[i].latched && seat.owner!=i && eject.owner!=i && !(armPanel.mask()>>i&1) &&
                               gripPick.pitch!=i && deckPick.hand!=i,detach.shoots(hands[i],i) || leverHas(detach.taking(hands[i],i),i,stands),dt,decks,!detach.out(i) || !detach.want);
            detach.side[i].points=detach.out(i) && fingerPoint.amount[i]>.5f;
            // Straight, the finger ends elsewhere, and so perhaps no longer over the deck.
            if(fingerPoint.amount[i]>0){
                poses[i].basis.position.x+=slid[i];
                slid[i]=decks.at(Ignition::fingertip(poses[i],i));
                poses[i].basis.position.x-=slid[i];
            }
            // The buttons of the new stick give way under the thumb, which goes over to them from the hat.
            poses[i].reach(stick.ready() && (levers.side[i].latched || detach.out(i)),hands[i].primary,hands[i].secondary,dt);
        }
        // An unmapped CAB03 can still render. Never arm controls at guessed
        // locations or let an invisible hand finish a captured switch.
        const bool visible=handModelVisible();
        const bool mapped=visible && switchesMapped;
        if(!visible) for(auto& pose:poses) pose.visible=false;
        // Nobody can press the starter: the power is on again. Never leave the pilot in the dark.
        if(!ignition.powered && !mapped) leaveCut();
        // The finger that works a switch is the one that is seen (BACKLOG 128): where the drawn hand is held off, by a finger that is closed
        // under it for instance, the switches have the fingertip there too, and not where the real one has gone on to.
        const CabinSway sway{std::exchange(tiltWas,pair.tilt),pair.tilt,plus(eyePoint,home)};
        for(int i=0;i<2;++i){
            poses[i].sway=sway;
            // How fast the hand goes, for the click of what it pushes. By itself: a panel that comes at it does not make it louder.
            const Vec by=sway.at(poses[i].basis.position),d=minus(minus(poses[i].basis.position,handWas[i]),by);
            swayOf[i][0]=d;swayOf[i][1]=by;
            const float v=poses[i].visible && handThere[i] && dt>.002f && dt<.1f?std::sqrt(dot(d,d))/dt:0.f;
            feel.speed[i]=v<5?std::max(v,.5f*feel.speed[i]):0.f;
            handWas[i]=poses[i].basis.position;handThere[i]=poses[i].visible;
        }
        heldOff[0]=heldOff[1]={};
        displaySwitch.held[0]=displaySwitch.held[1]={};
        aux.held[0]=aux.held[1]=voice.held[0]=voice.held[1]=master.held[0]=master.held[1]=sense.held[0]=sense.held[1]={};
        for(int i=0;i<2;++i) if(poses[i].visible && poses[i].actuator[3]==0 && !levers.side[i].latched && seat.owner!=i && gripPick.pitch!=i && deckPick.hand!=i){
            // No collision or magnet feedback in the button zone.
            heldOff[i]=scale(handStop.held(i),1-(mapped?PanelGuide::nearButton(poses[i],i):0.f));
            // It is the index finger that is held off. The thumb of a closed hand works COM, VOL and the rockers where it is.
            const bool points=Ignition::point(poses[i],i,touch[i].on).has_value();
            if(!points) heldOff[i]={};
            if(points && heldWas[i] && pair.tilted()) poses[i].sway.stops(swayOf[i][0],swayOf[i][1],minus(heldOff[i],*heldWas[i]),HandStop::enter);
            else if(points && heldWas[i]) poses[i].sway.drawn=minus(heldOff[i],*heldWas[i]);     // for StickKeys alone
            poses[i].sway.held=heldOff[i];
            heldNow[i]=points?std::optional<Vec>(heldOff[i]):std::nullopt;
            displaySwitch.held[i]=heldOff[i];
            aux.held[i]=voice.held[i]=master.held[i]=sense.held[i]=heldOff[i];
            poses[i].basis.position=plus(poses[i].basis.position,heldOff[i]);
        }
        for(int i=0;i<2;++i) heldWas[i]=std::exchange(heldNow[i],std::nullopt);
        // The seconds before a sortie are no scene to sit through: the switches of the start work in them.
        const bool watches=ride.on && !(ride.dark && starting());
        if(mapped && (stopped || !inputPaused && !watches && (startup || deck || cut.on) && damageState()!=2)){
            ignition.update(poses,dt);
            if(ignition.started && cut.on) revived=true;
        } else {
            ignition.release();
            if(rebooting || ignition.powered) ignition.animate(dt);     // begun, it goes on to its end whatever comes
        }
        powerUps+=ignition.sounds;
        coldStarts+=ignition.sounds && !rebooting;
        if(rebooting && ignition.done()) rebooting=false;
        if(cut.on && !starting()) cut.end();            // the picture stands: the hands have the AC again
        // The seat ring opens the system menu, wherever the pilot sits in his cabin (BACKLOG 197): before its start as well, while it
        // comes up, and down, whatever he waits for there. Not in a film. A hand on a lever cannot take it.
        // The ring rides on the seat: the unshifted panel is the seat's frame.
        const bool busy[2]{levers.side[0].latched || seat.owner==0 || gripPick.pitch==0 || deckPick.hand==0,
                           levers.side[1].latched || seat.owner==1 || gripPick.pitch==1 || deckPick.hand==1};
        const bool waits=stopped && reboot.active && !reboot.queued;
        // After REBOOT as well: the way home is never closed.
        const bool menuMay=mapped && (cut.on || !starting()) && !ride.on &&
                           (waits || cut.on && !inputPaused && damageState()!=2 || (!inputPaused && deck && damageState()!=2 && (!startup || ignition.powered)))
                           || mapped && !ride.on && systemMay && outOfAction();
        // The seat is where this pilot needs it, the hands count from the eyes.
        const Vec under=minus(home,Pilot::seated(home,bodysize::scale()).seat);
        eject.update(grasping,Stands{Pair::shifted(pair.board(),under),Pair::shifted(pair.panel,under)},dt,seatMapped && menuMay,busy);
        if(eject.pulse>=0) ignition.requestPause(eject.pulse);
        // SYSTEM on the left panel: the same call under the same conditions, so it also closes the menu as the ring does. While a
        // hand has the ring, that one alone counts.
        if(panelButtons.update(PanelButtons::System,poses,dt,buttonsMapped && menuMay && eject.owner<0))
            ignition.requestPause(panelButtons.by[PanelButtons::System]);
        bool controlsLive=mapped && !inputPaused && !menuUp && !ride.on && deck && !starting() && damageState()!=2 && !ignition.pausePulse && !adjusting();
        // REBOOT, the round button in the stripes: only where the controls work, so never in the dark, in a menu or in a film.
        if([&](auto& b){
               using B=std::remove_cvref_t<decltype(b)>;
               if constexpr(requires{B::Reboot;}) return b.update(B::Reboot,poses,dt,buttonsMapped && controlsLive && exposure && eject.owner<0);
               else return false;
           }(panelButtons)){
            cutPower();
            controlsLive=false;
        }
        const bool wasTracing=armPanel.mask()!=0;
        if(!traceSession || !deck || damageState()==2 || starting()) armPanel.reset();
        const auto traced=armPanel.mask();
        armPanel.update(poses,dt,traceSession && controlsLive);
        armPanel.limit((armRigs[0].valid()?armtrace::left:0u)|(armRigs[1].valid()?armtrace::right:0u));
        aux.update(stickKeys.only(poses,levers,dt),dt,controlsLive,!wasTracing && !armPanel.mask());
        if(aux.pulse>=AuxSwitches::LeftArm && aux.pulse<AuxSwitches::Count)
            purged|=1u<<(aux.pulse-AuxSwitches::LeftArm);
        tagPressed|=aux.tagHand>=0;
        detachPressed|=aux.detachHand>=0;
        {
            const auto act=allyTrial.step(dt,controlsLive);
            if(ally.update(poses,dt,controlsLive && !aux.purging()) || act==AllyTrial::Push) allylock::board().press();
            if(act==AllyTrial::Warn) allylock::board().warn(L"RAVEN");
            // What the switch says now is what the lamp and the display show, also when the co-op has taken it back.
            allyView=allylock::board().view();
            allyStand.step(dt,allyView.left>0 && !coopLine.stands() && !starting() && damageState()!=2);
            ally.show(dt,allyView.on);
            optionPad.update(poses,dt,controlsLive && optionsMapped && !aux.purging());
            // SENS, by the same rules. The hand that has only just let go of its stick means none of them (StickKeys::after).
            for(int i=0;i<2;++i){
                sense.follow(i,viewchoice::stageOf(viewchoice::get(i?viewchoice::SenseRight:viewchoice::SenseLeft)));
                sense.rests[i]=fingerPoint.free_[i]<StickKeys::after || ignition.busy(i);
            }
            sense.update(poses,dt,controlsLive && senseMapped && !aux.purging());
            sense.swing(dt);
        }
        if(!controlsLive && !inputPaused && (menuUp || ride.on || ignition.pausePulse || adjusting())) scan.rest();
        else scan.update(dt,controlsLive,poses,-1,aux.autoHand,aux.purging());
        // The voice is there from the garage on (BACKLOG 90): COM, VOL and MUTE work before the power is on and while it comes.
        const bool radioLive=(((deck || starting()) && !inputPaused) || damageState()==2) && !ignition.pausePulse;
        for(int i=0;i<2;++i) voice.taken[i]=ignition.busy(i);
        if(!mapped) voice.release();        // no hand to be seen: nobody holds it, and it stays as it is
        else if(inputPaused && !RestartHands::voiceClear(poses)) voice.release();
        else voice.update(poses,dt,radioLive);
        // MUTE: whenever COM and VOL can be used. Also with nobody else in the mission.
        if(panelButtons.update(PanelButtons::Mute,poses,dt,buttonsMapped && mapped && radioLive && (!inputPaused || RestartHands::voiceClear(poses))))
            voice.mute=!voice.mute;
        // The volume of everything: whenever COM and VOL can be used. A finger that has one of those has not this one as well.
        for(int i=0;i<2;++i) master.taken[i]=ignition.busy(i);
        master.update(poses,dt,masterMapped && mapped && radioLive && voice.digit()<0 && (!inputPaused || RestartHands::voiceClear(poses)));
        master.swing(dt);
        // DISPLAY, by the same rules. The hand at the lever below it means that one.
        for(int i=0;i<2;++i){
            displaySwitch.taken[i]=ignition.busy(i) || deckPick.hand==i;
            displaySwitch.grips[i]=deckMapped && deckPick.away(hands[i],i,pair.panel)<DisplaySwitch::beside;
        }
        displaySwitch.update(poses,dt,glassMapped && mapped && radioLive && (!inputPaused || RestartHands::voiceClear(poses)),viewchoice::get(viewchoice::SeeThrough)==1);
        displaySwitch.swing(dt);
        glass.step(displaySwitch.through && !starting() && damageState()!=2 && ignition.done(),dt);
        // PITCH LOCK: whenever COM and VOL can be used, also while the AC is down.
        const bool pitchMay=pitchMapped && mapped && radioLive && (!inputPaused || RestartHands::voiceClear(poses));
        pitchLever.update(gripPick.pitch,gripPick.at,dt,pitchMay,viewchoice::get(viewchoice::PitchLock)==1);
        // The hand on it goes with it, as it stands now.
        if(gripPick.pitch>=0) PitchGrip::hold(poses[gripPick.pitch],gripPick.pitch,pitchLever.angle());
        gripPick.live=pitchMay;
        // The lever of the side decks by the same rules.
        const bool deckMay=deckMapped && mapped && radioLive && (!inputPaused || RestartHands::voiceClear(poses));
        deckLever.update(deckPick.hand,deckPick.at,dt,deckMay);
        if(deckPick.hand>=0) DeckPick::hold(poses[deckPick.hand],deckPick.hand,deckLever.tip());
        deckPick.live=deckMay;
        // One tick for the hand that has changed something, see switch_feel.hpp.
        for(int i=0;i<2;++i) if(ignition.worked[i]>=0) feel.press(i,Ignition::buttons[ignition.worked[i]],ignition.worked[i]==Ignition::Starter?SwitchFeel::start:SwitchFeel::push);
        // Down, the starter asks for the restart over the squad's way: the hand that is on it.
        const bool asked=stopped && reboot.active && reboot.queued;
        if(asked && !restartAsked) for(int i=0;i<2;++i) if(poses[i].visible && poses[i].basis.usable()){
            const Vec off=minus(Ignition::fingertip(poses[i],i),Ignition::buttons[Ignition::Starter]);
            if(dot(off,off)<.06f*.06f) feel.press(i,Ignition::buttons[Ignition::Starter],SwitchFeel::start);
        }
        restartAsked=asked;
        if(aux.pulse!=AuxSwitches::None) feel.press(aux.pulseHand(),aux.pulseAt());
        feel.press(aux.autoHand,AuxSwitches::keyFace[AuxSwitches::Auto]);
        feel.press(aux.tagHand,AuxSwitches::keyFace[AuxSwitches::Tag]);
        feel.press(aux.detachHand,AuxSwitches::keyFace[AuxSwitches::Detach]);
        // The lock of a mount opens, or has the stick again: as heavy as the starter, from there.
        for(int i=0;i<2;++i) if(detach.side[i].came || detach.side[i].went) feel.press(i,plus(grips[i],{decks.off[i],0,0}),SwitchFeel::start);
        writtenDetach=pair.time;
        if(aux.repairHand>=0) feel.speed[aux.repairHand]=aux.came[aux.repairHand];
        feel.press(aux.repairHand,AuxSwitches::keyFace[AuxSwitches::Repair]);
        for(int i=0;i<2;++i) if(armPanel.dial.rattled[i]) feel.rattle(i,armtrace::TraceDial::top());
        if(armPanel.mask()!=traced) feel.press(armPanel.by,armtrace::Panel::pivot((armPanel.mask()^traced)&armtrace::left?0u:1u));
        feel.press(ally.by,AllyButton::face);
        if(optionPad.by>=0) feel.press(optionPad.by,OptionPad::face(std::max(0,optionPad.pressed)));
        feel.press(sense.by,sense.place);
        feel.press(voice.by,VoicePanel::socket);
        if(ignition.relay>=0){
            static constexpr Vec racks[Ignition::relays]={{.42f,.42f,.30f},{-.30f,.46f,-.42f},{.32f,.44f,-.40f},{-.10f,.50f,.62f},{-.44f,.50f,.36f},{.05f,1.62f,.55f}};
            feel.relay(ignition.relay%2,racks[ignition.relay]);
        }
        feel.press(master.by,MasterLever::socket);
        feel.press(displaySwitch.by,displaySwitch.tip());
        for(int k=0;k<PanelButtons::Count;++k) feel.press(panelButtons.by[k],PanelButtons::face(k));
        feel.knob(voice.adjusting()?voice.digit()%2:-1,voice.volume,VoicePanel::knob);
        feel.press(pitchLever.by,pitchLever.tip());
        feel.press(deckLever.by,deckLever.tip());
        if(seat.owner!=seatHand) feel.give(seat.owner,SwitchFeel::push);
        seatHand=seat.owner;
        if(gripPick.pitch!=pitchHand) feel.give(gripPick.pitch,SwitchFeel::push);
        pitchHand=gripPick.pitch;
        if(deckPick.hand!=deckHand) feel.give(deckPick.hand,SwitchFeel::push);
        deckHand=deckPick.hand;
        // All of them have seen the hands. From here on it is the drawn ones.
        for(int i=0;i<2;++i) poses[i].basis.position=minus(poses[i].basis.position,heldOff[i]);
        Vec aside[2]{};
        for(int i=0;i<2;++i){
            const auto of=[&](const auto& panel){
                if(const auto t=panel.touch(i);t.on && !touch[i].on) touch[i]=t;
                if(const Vec v=panel.aside(i);dot(v,v)>dot(aside[i],aside[i])) aside[i]=v;
            };
            touch[i]={};
            // The toggles of the start stand right ahead of the keys before the stick: in flight none of them draws a finger over.
            if(!(ignition.toggled(i) && !starting() && (aux.atDesk(i) || !ignition.touch(i).on))) of(ignition);
            of(displaySwitch);of(panelButtons);of(armPanel);of(aux);of(ally);of(optionPad);
        }
        // A button that was down under the finger and is not any more has come up. Not what stays where it is put.
        for(int i=0;i<2;++i){
            const bool springs=touch[i].on && !(aux.purging() && aux.touch(i).on) && !armPanel.touch(i).on && !displaySwitch.touch(i).on && (!ignition.touch(i).on || ignition.slot(i)==Ignition::Starter);
            if(capUp[i].step(touch[i].on,springs && touch[i].depth>=fingerfeel::now().fires,touch[i].face,dt) && radioLive && poses[i].visible) feel.comesUp(i,capUp[i].at);
        }
        const GlovePose tracked[2]{poses[0],poses[1]};
        const Vec noButtons[2]{};
        // The whole-hand magnet is reserved for the radio and its levers.
        magnet.update(poses,dt,noButtons,mapped && radioLive?&voice:nullptr,mapped && radioLive && masterMapped?&master:nullptr);
        {
            // After everything above has asked for the fingertips. An arm of the AC that follows a hand
            // (ARM TRACE) is not held up by the cabin.
            bool free[2];
            for(int i=0;i<2;++i) free[i]=!busy[i] && !levers.side[i].latched && seat.owner!=i && eject.owner!=i && !(armPanel.mask()>>i&1);
            for(int i=0;i<2;++i) handStop.pulled[i]=magnet.shift(i);
            for(int i=0;i<2;++i) handStop.touch[i]={touch[i].on,touch[i].face,touch[i].push,touch[i].depth>=fingerfeel::now().fires};
            for(int i=0;i<2;++i){
                const bool can=mapped && free[i] && tracked[i].visible && tracked[i].actuator[3]==0;
                const bool thumb=aux.byThumb(i) && !touch[i].on;
                const Vec aim=thumb?aux.aside(i):aside[i];
                const float reach=can?(touch[i].on || thumb || dot(aim,aim)>0?1.f:PanelGuide::nearButton(tracked[i],i)):0.f;
                guide[i].step(reach,thumb,aim,dt);
                if(reach>=1) free[i]=false;  // neither a wrist turn nor a hidden contact offset
                const auto end=Ignition::point(poses[i],i,touch[i].on);
                handStop.toSwitch[i]=can && !reach && end?SwitchNear::of(*end):0.f;
            }
            // The display of this core. On another one it stands elsewhere: the hands begin anew.
            if(handStop.solid.screen.follow(plain || seamStyle==~0u?-1:int(seamStyle&31))) handStop.reset();
            for(int i=0;i<2;++i) handStop.outBy[i]=slid[i];
            handStop.update(poses,dt,free);
            for(int i=0;i<2;++i){
                guide[i].follow(poses[i],tracked[i]);
                pilot.assist[i]=scale(guide[i].offset,guide[i].weight);
                pilot.assistThumb[i]=guide[i].thumb;
            }
        }
        if(armPanel.mask()) levers.clear();
        for(int i=0;i<2;++i){
            if(poses[i].visible) poses[i].basis.position.x+=slid[i];
            pilot.slid[i]=slid[i];
            // From here on it is a hand that is drawn, and no more one that works something.
            // Coming off and going back the hand goes from the mount to where it is, or the other way, and the stick with it.
            const float part=detach.side[i].drawn;
            if(part>0 && part<1){
                GlovePose other=poses[i];
                if(detach.out(i)){
                    other.onHandle(i,levers.side[i].lean(),false,levers.side[i].turn());
                    other.basis.position.x+=decks.off[i];
                    poses[i].between(other,1-part);
                }else if(levers.side[i].latched){
                    other.update(hands[i],anchor);
                    poses[i].between(other,part);
                }
            }
            way[i].show(poses[i]);
            if(detach.out(i)) poses[i].onGlove(fingerPoint.amount[i],hands[i].click,FingerPoint::further(poses[i],i,fingerPoint.amount[i],fingerPoint.gloves));
            const bool bare=!detach.out(i) && !levers.side[i].latched && seat.owner!=i && eject.owner!=i &&
                            !(armPanel.mask()>>i&1) && gripPick.pitch!=i && deckPick.hand!=i;
            pilot.fold[i]=fingerPoint.draw(i,poses[i],hands[i],bare,dt);
            pilot.decks[i]=decks.off[i];
        }
        if((showPilot && hasPilot()) || armPanel.mask()) pilot.update(pair,poses,aux.travel[AuxSwitches::Scan]);
        handsRest_((cut.on && !ride.on) || (awaited && !starting() && !ride.on) || restHeld);
        armPose=armFilter.track(pair.time,armPanel.mask(),armRigs,pilot,poses,pair.lining?pair.lining->tilt:0.f,hands,pair);
    }
    Levers levers;
};
}
