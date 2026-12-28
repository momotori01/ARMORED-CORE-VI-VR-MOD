// CPU-only regression for the --memory-garage hold rules. No game, window or input.
#include "memory_hold.hpp"
#include <iostream>
#include <string>
using namespace ac6::hold;
#define CHECK(x) do {if(!(x)){std::cerr<<"failed at "<<__LINE__<<"\n";return 1;}}while(false)
int main(){
    static_assert(defaultMinutes==20 && maxMinutes==20 && limitMs(20)==1200000ull);
    CHECK(minutes(nullptr,0)==20);
    CHECK(minutes(L"",0)==20);
    CHECK(minutes(L"1",1)==1);
    CHECK(minutes(L"2",1)==2);
    CHECK(minutes(L"09",2)==9);
    CHECK(minutes(L"20",2)==20);
    for(const wchar_t* bad:{L"0",L"00",L"21",L"99",L"x",L"-1",L" 2",L"2 "})
        CHECK(minutes(bad,unsigned(std::char_traits<wchar_t>::length(bad)))==20);
    CHECK(minutes(L"120",3)==20);
    // Reaching the garage never closes a hold run before the cap.
    const uint64_t title=80000,slowTitle=115000;
    for(uint64_t at:{12000ull,33000ull,45000ull,600000ull,limitMs(20)-1})
        CHECK(!close(true,1000,at,title,20));
    CHECK(close(true,1000,limitMs(20),title,20));
    CHECK(close(true,1000,limitMs(2),title,2));
    CHECK(!close(true,1000,limitMs(2)-1,title,2));
    // The title deadline and a failed attach still end the run.
    CHECK(!close(true,0,title,title,20));
    CHECK(close(true,0,title+1,title,20));
    CHECK(!close(true,0,slowTitle,slowTitle,20));
    CHECK(close(true,0,slowTitle+1,slowTitle,20));
    CHECK(close(false,0,0,title,20));
    CHECK(close(false,5000,6000,title,20));
    // A cap shorter than the title deadline still applies once.
    CHECK(close(true,0,limitMs(1),title,1));
    CHECK(returnFocus(0) && returnFocus(returnWindowMs-1) && !returnFocus(returnWindowMs));
    std::cout<<"PASS memory hold: cap 1..20 min, no camera close, title deadline kept\n";
    return 0;
}
