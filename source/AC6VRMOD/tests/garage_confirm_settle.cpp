// CPU-only regression. No game, window, device, key submission or timer sleeps.
#include "garage_inspect.hpp"
#include <iostream>
using namespace ac6::inspect;
#define CHECK(x) do {if(!(x)){std::cerr<<"failed at "<<__LINE__<<"\n";return 1;}}while(false)
int main(){
    static_assert(Review::settleMs==1200 && Review::totalMs==280000 && Review::validMs==30000);
    Review review;
    review.acTest=review.operation=true;
    unsigned extended=0;
    for(auto step:{Key::Up,Key::Operation,Key::Up,Key::OperationTest,Key::SelectYes,Key::TestDialog}){
        CHECK(review.settleAfterApproval(step)==1200);
        review.commit(step);
        const auto wait=review.settleAfterApproval(step);
        CHECK(wait==(step==Key::TestDialog?1800u:1200u));
        extended+=wait>Review::settleMs;
    }
    CHECK(extended==1 && review.locked() && review.allowed()=="LOCKED");
    CHECK(review.parse("AC_TEST_CONFIRM 1 2 3 4",1920,1080).key==Key::None);
    for(unsigned n=0;n<15;++n)CHECK(review.settleAfterApproval(Key::None)==1200);
    for(unsigned flags=0;flags<8;++flags)for(unsigned stage=0;stage<5;++stage){
        Review r;
        r.acTest=bool(flags&1);r.operation=bool(flags&2);r.leftUsed=bool(flags&4);r.stage=stage;
        for(unsigned k=0;k<=unsigned(Key::SelectYes);++k){
            bool delay=flags==7 && stage==3 && Key(k)==Key::TestDialog;
            CHECK(r.settleAfterApproval(Key(k))==(delay?1800u:1200u));
            CHECK(r.stage==stage);
        }
    }
    std::cout<<"PASS 520 combinations, one post-YES delay, LOCKED and existing budgets preserved\n";
}
