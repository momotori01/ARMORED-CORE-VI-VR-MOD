// What panel_print.hpp draws anew on the side panels: the words of the placard are inside it and apart from each other, and the places
// that the shader takes for the placard and for the panel round a speaker are those of the mesh, and nothing else is.
// How it looks: deck_runtime (rim-left, rim-right, placard).
// panel_print_test [cockpit.ac6mesh]
#include "ally_notice.hpp"
#include "panel_buttons.hpp"
#include "panel_print.hpp"
#include "purge_mount.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"panel_print line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace ac6;
namespace {
// The numbers of a table of the shader, without its remarks and without the names of its types.
std::vector<float> table(const std::string& text,const std::string& name){
    size_t at=text.find(name);
    CHECK(at!=text.npos);
    at=text.find('{',at);
    const size_t end=text.find("};",at);
    std::vector<float> out;
    for(size_t i=at;i<end;){
        if(text.compare(i,2,"//")==0){i=text.find('\n',i);continue;}
        if(text.compare(i,5,"float")==0 || text.compare(i,4,"uint")==0){i=text.find('(',i);continue;}
        if(std::isdigit(static_cast<unsigned char>(text[i])) || text[i]=='-' || text[i]=='.'){
            char* next=nullptr;
            out.push_back(std::strtof(text.data()+i,&next));
            i=size_t(next-text.data());
            continue;
        }
        ++i;
    }
    return out;
}
float cross2(const float* a,const float* b,float x,float y){return (b[0]-a[0])*(y-a[1])-(b[1]-a[1])*(x-a[0]);}
struct Face {float p[3][2];};
bool inside(const std::vector<Face>& faces,float x,float y){
    for(const auto& f:faces){
        const float a=cross2(f.p[0],f.p[1],x,y),b=cross2(f.p[1],f.p[2],x,y),c=cross2(f.p[2],f.p[0],x,y);
        if((a>=-1e-3f && b>=-1e-3f && c>=-1e-3f) || (a<=1e-3f && b<=1e-3f && c<=1e-3f)) return true;
    }
    return false;
}
struct Row {float x,y,w,h;};
std::vector<Row> words(){
    const auto rows=table(panelPrintShader,"placardRows["),text=table(panelPrintShader,"placardText["),letters=table(allyPanelShader,"allyText[");
    CHECK(rows.size()==44 && text.size()==22 && letters.size()==108);
    std::vector<Row> out;
    size_t used=50;
    for(size_t k=0;k<11;++k){
        const Row r{rows[4*k],rows[4*k+1],rows[4*k+2],rows[4*k+3]};
        const size_t first=size_t(text[2*k]),count=size_t(text[2*k+1]);
        CHECK(first>=50 && first+count<=letters.size());
        used=std::max(used,first+count);
        float whole=-20;
        for(size_t i=0;i<count;++i){const int id=int(letters[first+i]);whole+=id==11?58.f:id==99?74.f:132.f;}
        // All letters are as wide for their height as those on the buttons beside it, give or take an eighth.
        const float wide=100*r.w/whole/r.h;
        CHECK(wide>.58f && wide<.75f);
        for(const auto& o:out) CHECK(r.x>=o.x+o.w+1 || o.x>=r.x+r.w+1 || std::abs(r.y-o.y)>=.5f*(r.h+o.h)+.9f);
        out.push_back(r);
    }
    CHECK(used==letters.size());
    return out;
}
void asset(const char* file,const std::vector<Row>& rows){
    std::ifstream in(file,std::ios::binary);
    char tag[8]{};
    unsigned n{};
    CHECK(in.read(tag,8) && in.read(reinterpret_cast<char*>(&n),4) && n==PurgeMount::stockVertices);
    std::vector<PurgeMount::Vertex> v(n);
    CHECK(in.read(reinterpret_cast<char*>(v.data()),std::streamsize(n*sizeof(v[0]))));
    std::vector<Face> placard,panel[2];
    int others=0;
    for(unsigned i=0;i<n;i+=3){
        const Vec a=v[i].pos,b=v[i+1].pos,c=v[i+2].pos;
        const Vec m=cross(minus(b,a),minus(c,a));
        const float size=std::sqrt(dot(m,m)),turn=std::abs(m.y*.67070f-m.z*.74172f);
        if(size<1e-10f || turn<.99f*size || v[i].part!=0) continue;
        const auto up=[](Vec p){return p.y*.74172f+p.z*.67070f;};
        const auto high=[](Vec p){return p.y*.67070f-p.z*.74172f;};
        // The box of placardFace(): twelve triangles, the plate; no other one reaches into it.
        int within=0;
        for(Vec p:{a,b,c}) within+=p.x>.4155f && p.x<.4790f && up(p)>.6990f && up(p)<.7625f && high(p)>.0768f && high(p)<.0778f;
        if(within==3){
            Face f{};int k=0;
            for(Vec p:{a,b,c}){f.p[k][0]=1000*p.x-415.8f;f.p[k++][1]=1000*up(p)-716.3f;}
            placard.push_back(f);
        }
        else CHECK(!within);
        // Round the speakers: the panel, 76.16 mm out. What else faces the pilot there is further out than the ring.
        for(int s=0;s<2;++s){
            const Vec mid{s?.39342f:-.39207f,.65156f,.48649f};
            Face f{};int k=0;
            float near_=1;
            for(Vec p:{a,b,c}){
                const Vec d=minus(p,mid);
                f.p[k][0]=1000*d.x;f.p[k++][1]=1000*up(d);
                near_=std::min(near_,std::hypot(d.x,up(d)));
            }
            if(std::abs(high(a)-.07616f)<.0002f && std::abs(high(b)-.07616f)<.0002f && std::abs(high(c)-.07616f)<.0002f) panel[s].push_back(f);
            else if(near_<.0165f && high(a)>.0755f && high(a)<.0800f) ++others;
        }
    }
    CHECK(placard.size()==12 && !others);
    // Every word with 1 mm round it is on the placard, and so are the two marks.
    for(const auto& r:rows) for(float x:{r.x-1,r.x+.5f*r.w,r.x+r.w+1}) for(float y:{r.y-.5f*r.h-1,r.y,r.y+.5f*r.h+1}) CHECK(inside(placard,x,y));
    for(const auto [x,y]:{std::pair{30.8f,1.5f},{30.8f,5.2f},{39.f,-4.5f},{45.3f,.2f}}) CHECK(inside(placard,x,y));
    // The rim, its joint and the shade under it are on the panel all round.
    for(int s=0;s<2;++s) for(int k=0;k<72;++k){
        const float a=k*3.14159265f/36,r=16.5f+(std::cos(a)<0?-2.9f*std::cos(a):0);
        CHECK(inside(panel[s],r*std::sin(a),r*std::cos(a)));
    }
    std::puts("PASS CAB03: the plate of the placard with its words, and the panel round both speakers");
}
}
int main(int argc,char** argv){
    const auto rows=words();
    std::puts("PASS the words of the placard: inside the table, apart from each other");
    if(argc>1) asset(argv[1],rows);
}
