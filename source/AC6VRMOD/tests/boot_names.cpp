// The names on the start picture: whole, on their own panel, on every core.
#include "boot_names.hpp"
#include <cstdio>

int main(){
    using ac6::BootNames;
    using S=ac6::MonitorSeams;
    int bad=0;
    const auto want=[&](bool ok,const char* what,unsigned row,unsigned panel){
        if(!ok){++bad;std::printf("%s: core %u, panel %u\n",what,S::rows[row].core,panel);}
    };
    for(unsigned row=0;row<S::count;++row){
        bool used[16]{};
        for(int a=-64;a<=64;a+=2) for(int e=-10;e<=48;e+=2){
            const auto n=S::nearest(row,S::toward(float(a),float(e)));
            used[n.panel]=true;
        }
        BootNames::Place at[16];
        for(unsigned p=0;p<16;++p) at[p]=BootNames::find(row,p);
        for(unsigned p=0;p<16;++p){
            if(at[p].x==BootNames::none) continue;
            want(BootNames::fits(row,p,at[p]),"not whole",row,p);
            // Finer than the search looks: every part of the block is on one panel, also beside the letters.
            for(int i=0;i<=20;++i) for(int j=0;j<=12;++j){
                const float x=(at[p].x+BootNames::wide*float(i)/20)/.8f,y=(at[p].y-BootNames::high*float(j)/12)/.8f;
                const auto n=S::nearest(row,{std::sin(x)*std::cos(y),std::sin(y),std::cos(x)*std::cos(y)});
                if(n.angle<.01f || n.panel!=p && !(p==5 && n.panel==4)){want(false,"over a line",row,p);i=j=99;}
            }
        }
        // What the pilot sees without turning round has its name.
        want(at[0].x!=BootNames::none,"no name in front",row,0);
        want(at[1].x!=BootNames::none || at[12].x!=BootNames::none,"no name above",row,12);
        for(unsigned p:{2u,3u}) want(at[p].x!=BootNames::none,"no name beside",row,p);
        for(unsigned p:{8u,9u}) want(at[p].x!=BootNames::none || !used[p],"no name ahead of the side",row,p);
        // As it was agreed: the first name stays where it was, or close to it.
        want(std::hypot(at[0].x+.46f,at[0].y-.232f)<.10f,"the first name moved",row,0);
    }
    // One place for each panel of each row, as the shader counts them.
    const std::string text=BootNames::shader();
    std::size_t places=0;
    for(std::size_t i=0;(i=text.find("float2(",i))!=std::string::npos;++i) ++places;
    want(places==std::size_t(S::count)*16,"places in the table",0,unsigned(places));
    if(!bad) std::puts("boot names ok");
    return bad?1:0;
}
