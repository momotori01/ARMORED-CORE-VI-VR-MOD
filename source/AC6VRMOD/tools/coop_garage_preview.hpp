#pragma once
// Offscreen preview only. No window, device context, controller or game hooks.
#define NOMINMAX
#include <windows.h>
#include <gdiplus.h>
#include <algorithm>
#include <iostream>
#include <memory>
#include <fcntl.h>
#include <io.h>
#include <stdexcept>
#include <string>
#include "coop_garage_invite.hpp"
#pragma comment(lib, "gdiplus.lib")

namespace garage_preview {
using namespace Gdiplus;
using Row=ac6::CoopGarageRow;
constexpr int width=1920,height=1080;
using Pixels=std::array<BYTE,width*height*3>;
using ImageData=std::unique_ptr<Pixels>;
inline ImageData read() {
    auto pixels=std::make_unique<Pixels>();
    if(!std::cin.read(reinterpret_cast<char*>(pixels->data()),pixels->size()))
        throw std::runtime_error("short input");
    for(size_t i=0;i<pixels->size();i+=3) std::swap((*pixels)[i],(*pixels)[i+2]);
    return pixels;
}
inline void send(Pixels& pixels) {
    for(size_t i=0;i<pixels.size();i+=3) std::swap(pixels[i],pixels[i+2]);
    if(!std::cout.write(reinterpret_cast<const char*>(pixels.data()),pixels.size()))
        throw std::runtime_error("write failed");
}
inline void rect(Graphics& g,Color c,int x,int y,int w,int h) {
    SolidBrush b(c);
    g.FillRectangle(&b,x,y,w,h);
}
inline std::wstring wide(std::string_view s) {
    wchar_t buffer[64]{};
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),buffer,63))
        throw std::runtime_error("missing caption");
    return buffer;
}
inline std::wstring label(ac6::CoopMenu::Action action) {
    return wide(ac6::coopMenuLabel(action,true));
}
inline void caption(Graphics& g,const std::wstring& text,int x,int center,int size,Color ink) {
    FontFamily font(L"Yu Gothic");
    GraphicsPath p;
    if(p.AddString(text.c_str(),-1,&font,FontStyleBold,static_cast<REAL>(size),
                   PointF(0,0),StringFormat::GenericTypographic())!=Ok)
        throw std::runtime_error("Yu Gothic Bold required");
    RectF bounds;
    p.GetBounds(&bounds);
    Matrix m(1,0,0,1,x-bounds.X,center-bounds.Y-bounds.Height/2);
    p.Transform(&m);
    SolidBrush brush(ink);
    g.FillPath(&brush,&p);
}
// Independent geometric lettering. No bitmap or glyph is extracted from AC6.
inline void title(Graphics& g,Color ink) {
    Pen stroke(ink,2.65f);
    stroke.SetLineJoin(LineJoinRound);
    for(int i=0;i<4;++i) {
        const float x=155.5f+i*21;
        const float y=467.5f;
        GraphicsPath letter;
        if(i==3) {
            letter.AddLine(x,y+12.5f,x,y);
            letter.AddLine(x,y,x+13,y);
            letter.AddBezier(x+13,y,x+17.5f,y,x+17.5f,y+7.2f,x+13,y+7.2f);
            letter.AddLine(x+13,y+7.2f,x,y+7.2f);
        } else {
            letter.AddLine(x+16,y+4,x+16,y+3.5f);
            letter.AddBezier(x+16,y+3.5f,x+16,y,x+15,y,x+9,y);
            letter.AddBezier(x+9,y,x+0.2f,y,x,y,x,y+6.25f);
            letter.AddBezier(x,y+6.25f,x,y+12.5f,x+0.2f,y+12.5f,x+9,y+12.5f);
            letter.AddBezier(x+9,y+12.5f,x+15,y+12.5f,x+16,y+12.5f,x+16,y+9);
            letter.AddLine(x+16,y+9,x+16,y+8.5f);
            if(i) letter.CloseFigure();
        }
        g.DrawPath(&stroke,&letter);
    }
    SolidBrush arrow(ink);
    Point points[]={{417,467},{426,474},{417,480}};
    g.FillPolygon(&arrow,points,3);
}
inline void band(Graphics& g,int x,int y) {
    for(int i=0;i<330;++i) {
        const auto alpha=static_cast<BYTE>(93-29*i/330);
        rect(g,Color(alpha,226,251,253),x+i,y,1,48);
    }
    rect(g,Color(194,222,240,242),x-23,y,2,48);
}
inline void paint(const Pixels& frame,const Pixels& unlit,Row::Paint state,
                  const ac6::CoopPrep* prep=nullptr,
                  ac6::CoopGarageInvite::Step step=ac6::CoopGarageInvite::Step::Browse) {
    using S=ac6::CoopGarageInvite::Step;
    using A=ac6::CoopMenu::Action;
    const bool lobby=step==S::Lobby;
    const bool waiting=step==S::WaitingView || step==S::Entering;
    std::wstring help=state==Row::Paint::Entry ? L"部隊を作成し、フレンドを招待します" :
                                                  L"フレンドと協力プレイを開始します";
    auto pixels=std::make_unique<Pixels>(frame);
    const bool selected=state==Row::Paint::Selected || state==Row::Paint::Entry;
    if(selected) {
        // Same recording, neutral OPERATION only. This substitution is a
        // local mock; production needs the stock unhighlighted draw.
        for(int y=509;y<565;++y) {
            const int i=3*(y*width+88);
            std::copy_n(unlit.data()+i,3*360,pixels->data()+i);
        }
    }
    {
        Bitmap surface(width,height,width*3,PixelFormat24bppRGB,pixels->data());
        Graphics g(&surface);
        if(g.GetLastStatus()!=Ok) throw std::runtime_error("no memory surface");
        const Color ink(220,239,243);
        const bool entry=state==Row::Paint::Entry;
        if(selected) {
            band(g,113,450);
            rect(g,Color(20,30,35),84,738,602,48);
            for(int x=686;x<852;++x)
                rect(g,Color(static_cast<BYTE>(255*(852-x)/166),20,30,35),x,738,1,48);
            for(int y=739;y<786;y+=3)
                for(int x=86;x<815;x+=3) rect(g,Color(33,45,50),x,y,1,1);
        }
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        if(state!=Row::Paint::Hidden) title(g,ink);
        if(entry) {
            g.SetSmoothingMode(SmoothingModeNone);
            // Keep the native license, funds and bottom prompts untouched.
            for(int y=86;y<738;++y) {
                int opacity=115;
                if(y<134) opacity=115*(y-86)/48;
                if(y>560) opacity=115*(738-y)/178;
                LinearGradientBrush tint(Point(840,y),Point(1220,y),
                    Color(static_cast<BYTE>(opacity),6,12,15),Color(0,6,12,15));
                rect(g,Color(static_cast<BYTE>(opacity),6,12,15),0,y,840,1);
                g.FillRectangle(&tint,840,y,380,1);
            }
            rect(g,Color(150,9,16,20),469,119,390,lobby?207:144);
            rect(g,Color(110,205,222,223),483,133,2,lobby?175:112);
            const Color dim(102,113,116);
            const bool ready=lobby && prep && prep->enabled(A::Ready);
            if(!waiting) band(g,506,step==S::Accept || ready ? 197 : 134);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            if(lobby && prep) {
                const bool checked=prep->ui().checked();
                caption(g,label(A::Garage),547,158,19,prep->enabled(A::Garage)?ink:dim);
                caption(g,label(A::Ready),579,221,19,ready?ink:dim);
                caption(g,label(A::Leave),547,284,19,ink);
                Pen box(ready?ink:dim,1.5f);
                g.DrawRectangle(&box,548,213,15,15);
                if(checked) {
                    Pen check(Color(177,248,251),2.6f);
                    g.DrawLine(&check,551,220,555,224);
                    g.DrawLine(&check,555,224,563,214);
                }
                help=wide(ac6::CoopPrep::caption(prep->status(),true));
                if(!prep->ui().state().mission) help+=L"　／　ホストのミッション選択を待っています";
                else if(checked) help+=L"　／　ホストの出撃を待っています";
                else if(ready) help+=L"　／　出撃準備ができたらチェックを入れてください";
            } else {
                caption(g,label(A::Create),547,158,19,waiting?dim:ink);
                caption(g,label(A::Accept),547,221,19,step==S::Accept?ink:dim);
                if(step==S::Accept) help=L"フレンドの招待に応じて部隊に参加します";
                if(waiting) help=L"部隊の参加情報を確認しています";
            }
        }
        if(selected) caption(g,help,94,762,18,ink);
        g.Flush(FlushIntentionSync);
    }
    send(*pixels);
}
} // namespace garage_preview
