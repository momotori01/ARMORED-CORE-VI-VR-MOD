// CPU-only. No window, game, runtime, controller or keyboard.
#include "log.h"
#undef LOGI
#define LOGI(...) ((void)0)
#include "garage_inspect_win.hpp"
#include "ac_test_button.hpp"
#include <cstdio>
#include <filesystem>

using namespace ac6::inspect;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;} } while(false)
int main(){
    Review r{};
    r.acTest=true;
    auto accept=[&](std::string_view cmd){return r.parse(cmd,1920,1080).key;};
    constexpr auto test="AC_TEST 103 196 279 46";
    constexpr auto left="AC_TEST_SELECT_YES 854 467 212 61 974 554 338 75";
    constexpr auto confirm="AC_TEST_CONFIRM 854 467 212 61 608 554 338 75";
    for(unsigned step=0;step<4;++step){
        for(bool acTest:{false,true}) for(bool operation:{false,true}){
            r={};r.stage=step;r.acTest=acTest;r.operation=operation;
            REQUIRE(accept(left)==(acTest && operation && step==2?Key::SelectYes:Key::None));
            REQUIRE(accept(confirm)==Key::None);
            REQUIRE(r.parse(left,1280,720).key==Key::None);
            r.leftUsed=true;
            REQUIRE(accept(left)==Key::None);
            REQUIRE(accept(confirm)==(acTest && operation && step==2?Key::TestDialog:Key::None));
            REQUIRE(r.parse(confirm,1280,720).key==Key::None);
        }
    }
    r={};r.acTest=true;
    for(unsigned i=0;i<4;++i){
        for(auto denied:{"UP 97 194 337 55","DOWN 97 194 337 55","CORE 98 480 318 55",
                         "RIGHT 97 194 337 55","LEFT 97 194 337 55","RB 97 194 337 55"})
            REQUIRE(accept(denied)==Key::None);
        REQUIRE(accept("AC_DESIGN 99 125 242 62")== (i==0?Key::Design:Key::None));
        REQUIRE(accept("ASSEMBLY 505 131 204 53")== (i==1?Key::Assembly:Key::None));
        REQUIRE(accept(test)==(i==2?Key::AcTest:Key::None));
        REQUIRE(accept("AC_TEST 98 480 318 55")==Key::None);
        REQUIRE(r.parse(test,2560,1440).key==Key::None);
        if(i<3) r.commit(i==0?Key::Design:i==1?Key::Assembly:Key::AcTest);
    }
    REQUIRE(r.locked());
    r={};r.operation=r.acTest=true;
    constexpr auto enter="OPERATION 111 514 224 46";
    constexpr auto selectTest="AC_TEST 495 331 180 36";
    for(unsigned step=0;step<4;++step){
        for(auto denied:{"MISSION 505 320 220 54","SORTIE 505 320 220 54","AC_DESIGN 99 125 242 62",
                         "ASSEMBLY 505 131 204 53","CORE 98 480 318 55","BUY 505 320 220 54",
                         "RIGHT 505 320 220 54","LEFT 505 320 220 54","YES 745 552 170 46",
                         "AC_TEST 541 126 138 52","AC_TEST 505 197 270 42","AC_TEST 505 261 220 50",
                         "AC_TEST_SELECT_YES 854 467 212 61","AC_TEST_SELECT_YES 854 467 212 61 608 554 338 75",
                         "AC_TEST_SELECT_YES 854 467 212 61 974 554 338 75 LEFT",
                         "AC_TEST_SELECT_YES 854 467 212 61 974 554 338 75 0",
                         "AC_TEST_SELECT_YES 854 467 212 61 974 554 338 4294967296",
                         "AC_TEST_SELECT_YES 854 467 212 61 974 480 338 75",
                         "AC_TEST_SELECT_YES 854 467 212 61 974 554 338 42",
                         "AC_TEST_SELECT_YES 854 467 212 42 974 554 338 75",
                         "AC_TEST_CONFIRM 690 450 540 68","AC_TEST_CONFIRM 690 450 540 68 745 480 170 46",
                         "AC_TEST_CONFIRM 690 450 540 68 1250 552 170 46",
                         "AC_TEST_CONFIRM 690 450 540 68 745 350 170 46",
                         "AC_TEST_CONFIRM 690 450 540 68 745 552 170 46 DOWN",
                         "OPERATION 99 125 242 62","AC_TEST 476 1024 136 32"})
            REQUIRE(accept(denied)==Key::None);
        REQUIRE(accept("UP 99 125 242 62")== (step<2?Key::Up:Key::None));
        REQUIRE(accept("DOWN 99 125 242 62")== (step<2?Key::Down:Key::None));
        REQUIRE(accept(enter)==(step==0?Key::Operation:Key::None));
        REQUIRE(accept(selectTest)==(step==1?Key::OperationTest:Key::None));
        REQUIRE(accept(confirm)==Key::None);
        REQUIRE(accept(left)==(step==2?Key::SelectYes:Key::None));
        if(step==2){
            REQUIRE(r.allowed()=="AC_TEST_SELECT_YES" && Review::stepCode(accept(left))==3);
            r.commit(accept(left));
            REQUIRE(r.stage==2 && r.allowed()=="AC_TEST_CONFIRM" && accept(left)==Key::None);
            REQUIRE(accept(confirm)==Key::TestDialog);
            REQUIRE(accept("AC_TEST_CONFIRM 854 467 212 61 974 554 338 75")==Key::None);
            REQUIRE(accept("AC_TEST_CONFIRM 854 467 212 61 608 554 338 75 LEFT")==Key::None);
            REQUIRE(accept("AC_TEST_CONFIRM 854 467 212 61 608 554 338")==Key::None);
            REQUIRE(accept("LEFT 854 467 212 61")==Key::None);
        }
        if(step<3){
            r.commit(Key::Up); REQUIRE(r.stage==step);
            auto k=accept(step==0?enter:step==1?selectTest:confirm);
            REQUIRE(Review::stepCode(k)==(step?6u:5u));
            r.commit(k);
        }
    }
    REQUIRE(r.locked() && Review::stepCode(Key::AcTest)==0);
    std::puts("PASS OPERATION: fourth row, reviewed NO -> one Left -> separate YES -> one confirm");
    for(auto key:{Key::SelectYes,Key::TestDialog}){
        Crop box{key==Key::SelectYes?974u:608u,554,338,75};
        std::vector<uint8_t> pixels(box.w*box.h*3,86);
        REQUIRE(!highlighted(key,box,pixels));
        std::fill(pixels.begin(),pixels.end(),uint8_t(135));
        REQUIRE(highlighted(key,box,pixels));
        REQUIRE(!highlighted(key==Key::SelectYes?Key::TestDialog:Key::SelectYes,box,pixels));
        pixels.pop_back(); REQUIRE(!highlighted(key,box,pixels));
    }
    r={};r.stage=2;
    REQUIRE(accept("CORE 98 480 318 55")==Key::Core && accept(test)==Key::None);
    REQUIRE(accept("DOWN 97 194 337 55")==Key::Down);
    REQUIRE(Review::matchesStart("8457951\r\n",8457951));
    for(auto bad:{"","0","08457951","8457950","8457951\nYES","8457951 1","18446744073709551616"})
        REQUIRE(!Review::matchesStart(bad,8457951));
    TestButton rb{};
    XINPUT_STATE p{};
    REQUIRE(!rb.read(p,0,true) && rb.arm(20) && !rb.arm(21));
    REQUIRE(rb.read(p,23,true) && p.Gamepad.wButtons==XINPUT_GAMEPAD_RIGHT_SHOULDER);
    auto n=p.dwPacketNumber;
    p={}; REQUIRE(rb.read(p,25,true) && !p.Gamepad.wButtons && p.dwPacketNumber!=n);
    REQUIRE(!rb.read(p,26,true) && !rb.arm(27));
    REQUIRE(std::string_view(rb.outcome)=="released");
    for(int mode=0;mode<4;++mode){
        TestButton b{};
        XINPUT_STATE pad{};
        REQUIRE(b.arm(0));
        if(mode==1 || mode==3) REQUIRE(b.read(pad,4,true));
        if(mode<2) b.expire(101);
        else REQUIRE(!b.read(pad,101,true));
        constexpr std::string_view outcomes[]{"no-eligible-read","no-release-read","first-read-late","release-late"};
        REQUIRE(b.outcome==outcomes[mode] && !b.read(pad,102,true));
        std::printf("PASS %s\n",b.outcome);
    }
    for(int fault=0;fault<6;++fault){
        TestButton b{};
        XINPUT_STATE state{71,{}};
        REQUIRE(b.arm(0));
        if(fault==0) state.Gamepad.wButtons=XINPUT_GAMEPAD_A;
        if(fault==1) state.Gamepad.bLeftTrigger=31;
        if(fault==2) state.Gamepad.sThumbRY=8200;
        if(fault==3) b.cancel();
        REQUIRE(!b.read(state,fault==4?100:1,fault!=5) && state.dwPacketNumber==71);
        constexpr std::string_view outcomes[]{"physical-button","physical-trigger","physical-stick",
                                               "cancelled","first-read-late","focus-lost"};
        REQUIRE(b.outcome==outcomes[fault]);
        std::printf("PASS %s\n",b.outcome);
        REQUIRE(!b.arm(120) && !b.read(state,121,true));
    }
    Session session{};
    session.review.acTest=true;session.review.stage=3;
    session.testRequestImage=4;session.number=4;
    session.phase=Session::Phase::Await;session.published=8457951;
    session.released=[](){return true;};
    REQUIRE(!session.testImageReady(8457952));
    session.number=5;
    REQUIRE(session.testImageReady(8457952) && !session.testImageReady(8487951));
    session.stale=true; REQUIRE(!session.testImageReady(8457952));session.stale=false;
    session.released=[](){return false;};REQUIRE(!session.testImageReady(8457952));
    session.review.operation=true;session.released=nullptr;
    REQUIRE(!session.testImageReady(8457952));
    session.review.stage=2;
    session.testRequestImage=session.number;
    REQUIRE(!session.dialogReady(Key::SelectYes) && !session.dialogReady(Key::TestDialog));
    ++session.number;
    REQUIRE(session.dialogReady(Key::SelectYes) && !session.dialogReady(Key::TestDialog));
    session.review.commit(Key::SelectYes);
    session.testRequestImage=session.number;
    REQUIRE(!session.dialogReady(Key::TestDialog) && !session.dialogReady(Key::SelectYes));
    ++session.number;
    REQUIRE(session.dialogReady(Key::TestDialog) && !session.dialogReady(Key::SelectYes));
    REQUIRE(!session.testImageReady(8457952));
    session.review.commit(Key::TestDialog);
    REQUIRE(!session.dialogReady(Key::TestDialog) && !session.dialogReady(Key::SelectYes));
    session.operationConfirmed=true;
    REQUIRE(session.testImageReady(8457952));
    session.testRequestImage=session.number;REQUIRE(!session.testImageReady(8457952));
    ++session.number;REQUIRE(session.testImageReady(8457952));
    session.released=[](){return true;};
    for(bool operation:{false,true}){
        session.review.operation=operation;
        session.acTestStarted=false;
        std::wstring dir=L"test-ac-controls-"+std::to_wstring(GetCurrentProcessId())+L"-"+
                         std::to_wstring(GetTickCount64())+(operation?L"-operation\\":L"-rb\\");
        REQUIRE(std::filesystem::create_directory(dir));
        session.request=dir+L"image.req";
        std::ofstream((dir+L"ac-test.start").c_str(),std::ios::binary)<<"8457951\n";
        REQUIRE(session.acceptStart(dir,8457953) && session.acTestStarted);
        REQUIRE(Session::exists(dir+L"ac-test.start.used") && !Session::exists(dir+L"ac-test.start"));
    }
    std::puts("PASS: restricted route, ordinary CORE, single RB, conflict, expiry, manual start");
    return 0;
}
