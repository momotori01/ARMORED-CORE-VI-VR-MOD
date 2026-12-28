#pragma once
// How a finger works the switches of the cabin, all the numbers in one place (BACKLOG 128). Metres, seconds, radians. Who uses them:
// PushFinger (finger_push.hpp), the places of the switches, the drawn hand (hand_stop.hpp), the tick and the click (switch_feel.hpp).
namespace ac6::fingerfeel {
// Down and up.
struct Step {
    const char* name;
    float fires;                        // so far behind the face it clicks, and falls to its stop
    float lags;                         // up to there it goes in this much slower than the finger
    float back;                         // drawn back so far from the deepest place, it comes up again
    float strength,length;              // of the tick, by those below
    int sound;                          // spark::clickChosen, 0 = as ever
};
inline constexpr Step steps[3]={{"light",.0020f,.8f,.004f,.75f,.67f,0},{"standard",.0035f,.7f,.005f,1,1,0},{"heavy",.0050f,.55f,.006f,1,1.4f,3}};
inline int chosen=1;                    // nothing but the key of a recorded check changes it (Display::feel), on the thread that draws
inline const Step& now(){return steps[chosen];}
inline constexpr float fires=steps[1].fires;
inline constexpr float keeps=1;         // for `back` of a place: what is held down for a time comes up in front of its face only
inline constexpr float off=.003f;       // so far in front of it again the finger has let go
inline constexpr float rise=.003f;      // so far in front of it the finger has to be before it can push (again)
inline constexpr float slip=.030f;      // pushed, it may drift so far beside it: the button stays down
inline constexpr float early=.004f;     // not pushed yet, so far
inline constexpr float stays=.060f;     // seconds that it is seen at its stop at least: a fast finger is out of it again in the next picture
// To the side: beside what is drawn of a button.
inline constexpr float seam=.005f;      // the pad of a fingertip is still on the edge of a cap
inline constexpr float round=.007f;     // what stands free, a toggle: the side of the finger has it as well
// The hand that is drawn.
inline constexpr float nears=.032f;     // from here on it is seen to go for the button
inline constexpr float pull=.009f;      // so far sideways at the most, to the middle of the cap
inline constexpr float mostTurn=1.05f;  // the hand turns so far about its fingertip where another finger would hold it off
inline constexpr float turnBack=.12f;   // and so fast back
inline constexpr float catchUp=.02f;    // and in this time to where the real finger is, once nothing is in its way
inline constexpr float onCap=.007f;     // the drawn fingertip is no further beside the middle of a button that is down
inline constexpr float keptOff=.003f;   // held off further than this all the same, the switches have the finger there, too
// What is felt, 0..1 and milliseconds. It comes when the picture in which the button is pushed reaches the eyes, and so does the click.
inline constexpr float pushTick=.60f;inline constexpr int pushMs=18;
inline constexpr float motorMs=10;  // from the order to the finger: the radio and the motor. So much before the picture it is given
inline constexpr float upTick=.25f;inline constexpr int upMs=10;    // it comes up again
inline constexpr float upLoud=.40f;                                 // and its click, -8 dB
inline constexpr float slowPush=.15f,fastPush=.80f;               // metres a second: its click is 3 dB quieter, and 3 dB louder
inline constexpr float mostLouder=1.41f;
inline constexpr float markTick=.25f;inline constexpr int markMs=10;// a tenth of the volume knob
inline constexpr float valveTone=170;                               // Hz: the controllers of Valve are said to do nothing without
inline constexpr float startTick=.75f;inline constexpr int startMs=50;
} // namespace ac6::fingerfeel
