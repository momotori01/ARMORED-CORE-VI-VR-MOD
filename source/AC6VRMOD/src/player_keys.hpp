#pragma once
#include <windows.h>

// F7 (hands only or the whole body) and F10 (hold the sticks or toggle) change the cabin without a word on the screen. A player has both in the launcher
// and in VR MENU, so in a player's game the keys do nothing. A check with the headset (AC6VR_HMD_RECORD=1) keeps them, and so do the keys made for trials.
namespace playerkeys {
inline bool one(const wchar_t* name){wchar_t v[3]{};return GetEnvironmentVariableW(name,v,3)==1 && v[0]==L'1';}
inline bool check(){return one(L"AC6VR_HMD_RECORD") || one(L"AC6VR_TRIAL_KEYS");}
}
