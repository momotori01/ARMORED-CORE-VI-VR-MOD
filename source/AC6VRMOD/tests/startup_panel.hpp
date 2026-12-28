#pragma once
#include "../src/startup_panel.hpp"
#include <charconv>
#include <string_view>

// Check the actual HLSL tables before D3D is available. The path endpoints
// must leave room for eight units of stroke on every side of the cap box.
inline bool startupPanelTests(){
    using std::string_view;
    constexpr string_view shader=ac6::startupPanelShader;
    auto table=[](string_view text,string_view name){
        auto start=text.find(name);
        if(start==string_view::npos) return string_view{};
        auto begin=text.find('{',start),end=text.find('}',start);
        if(begin>=end || end==string_view::npos) return string_view{};
        return text.substr(begin+1,end-begin-1);
    };
    auto number=[](string_view& s,int& value){
        auto pos=s.find_first_of("-0123456789");
        if(pos==string_view::npos) return false;
        auto result=std::from_chars(s.data()+pos,s.data()+s.size(),value);
        if(result.ec!=std::errc{}) return false;
        s.remove_prefix(result.ptr-s.data());
        return true;
    };
    constexpr string_view alphabet="STANDBYREOLIC";
    auto letters=table(shader,"panelLetters[");
    int id=0;
    for(char c:string_view("STANDBYREADYONLINEACSEN")){
        if(!number(letters,id) || id<0 || size_t(id)>=alphabet.size() || alphabet[id]!=c)
            return false;
    }
    if(number(letters,id)) return false;
    auto offsets=table(shader,"panelOffsets[");
    auto paths=table(shader,"panelPaths[");
    int first=0,last=0;
    if(!number(offsets,first) || first!=0) return false;
    for(char c:alphabet){
        if(!number(offsets,last) || last<=first || last-first>12) return false;
        const int right=c=='I'?8:104;
        bool topEdge=false,bottomEdge=false,leftEdge=false,rightEdge=false;
        auto vertex=[&](int x,int y){
            topEdge|=y==8; bottomEdge|=y==92;
            leftEdge|=x==8; rightEdge|=x==right;
            return x>=8 && x<=right && y>=8 && y<=92;
        };
        for(int i=first;i<last;++i){
            auto start=paths.find("int4(");
            if(start==string_view::npos) return false;
            paths.remove_prefix(start+5);
            int x,y,u,v;
            if(!number(paths,x) || !number(paths,y) || !number(paths,u) || !number(paths,v))
                return false;
            if(x<0){
                if(x < -104 || y<8 || y>92 || u < -50 || u>50 || !u || (v!=u && v!=-u))
                    return false;
                if(!vertex(-x+u,y) || !vertex(-x,y+v)) return false;
            }else if((x==u && y==v) || !vertex(x,y) || !vertex(u,v)) return false;
        }
        if(!topEdge || !bottomEdge || !leftEdge || !rightEdge) return false;
        first=last;
    }
    return paths.find("int4(")==string_view::npos && !number(offsets,last);
}
