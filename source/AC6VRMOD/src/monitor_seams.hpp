#pragma once
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

namespace ac6 {
// How the monitor is divided, core by core: 7 to 12 panels on the ribs of that
// core (docs/monitor.md). A line is thin, black and runs from the canopy trim
// or another line to the next one. The shader in monitor.hpp works on the same
// parts as the functions here.
struct MonitorSeams {
    struct Row {
        unsigned core;
        // Width of its lines, 1 = `width`. How round the core is, 0..1 (for
        // the start-up picture, boot_picture.hpp).
        float wide,round;
        // Its display rises from the canopy rail of the cabin and has round
        // corners (docs/monitor.md). Seat metres from the fixed eye, h over
        // `foot`, u=h/high, s=z+rake*h:
        // (x/side)^4+(s/depth)^4+lean*u+(1-lean)*u^4=1, depth being `ahead`
        // for s>0 and `behind` for s<0. lean: 0 a box .. 1 drawn in upwards.
        // No core has more of anything than the first row. A core with flat
        // plates (`plates`) is made of those instead; its shape stays the box
        // that they lie in or near.
        struct Shape { float side,ahead,behind,high,lean; } shape;
        // Its lines, seen from the fixed eye of the seat. Azimuth (0 ahead, 90
        // to the right) and elevation in degrees; the left side mirrors them.
        //   Mx,y    start here            Lx,y    straight on to
        //   Cx,y    a round line that goes on without a corner (from the
        //           middle: starts level) Ax,y,s  bulging s degrees to the left
        //   Pl,r    panels to the left and right of the way, from here on, on
        //           the right side of the seat. On its left side an odd number
        //           over 1 is one less, or Pl,r,l,r says which
        //   S B     only on the right side / both sides again
        // Panels: 0 front, 12 over the front, 1 roof, 14 behind the roof; left,
        // right: 2/3 side, 8/9 ahead of it, 6/7 over it, 10/11 over it behind,
        // 4/5 back (4 alone when it is one).
        const char* lines;
    };
    static constexpr Row rows[]={
        // The form for every core that is not in the list, and for all cores
        // unless they are told apart.
        // Two storeys of flat panels, for any core.
        {0, 1, .15f, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,30 L34,25.58 P7,9 L68,33 P7,3 L128,39 P14,4 L180,32 P9,0 M34,25.58 L35.09,-41 "
            "P3,9 M68,33 L70.14,-38 P4,3 M128,39 L132.28,-30.99 P12,7 M34,25.58 L41,59.6 P1,7 "
            "L139.4,57.1 P14,7 L128,39 P12,1 M41,59.6 L0,66.12 P1,14 M139.4,57.1 L180,63.84"},
        // 1010: an eight-sided front, all its corners cut.
        {1010, 1.05f, 0, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,29.25 L18.09,28.03 P7,0 L36.81,12.36 P3,0 L34.13,-1.35 L14.62,-45.19 P12,7 M18.09,28.03 "
            "L70.35,57.03 P14,11 L145.61,39.38 P12,14 M70.35,57.03 L0,77.69 P14,4 M145.61,39.38 L180,44.84 P7,3 "
            "M36.81,12.36 L78.23,13.3 P11,3 L140.28,3.15 P4,11 M145.61,39.38 L140.28,3.15 P4,3 L147.9,-37.73 "
            "P11,7 M70.35,57.03 L78.23,13.3"},
        // 1011: the same hull lighter: a six-sided front, one long slanting edge each side.
        {1011, .95f, 0, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P1,0 M0,34.98 L21.83,33.01 P9,0 L35.44,10.94 P3,0 L16.52,-45.01 P1,9 M21.83,33.01 L44.6,50.21 "
            "P1,11 L145.52,39.48 P1,4 M145.52,39.48 L180,44.98 P9,3 M35.44,10.94 L72.56,6.41 P11,3 "
            "L140.53,-8.29 P4,11 M145.52,39.48 L140.53,-8.29 P4,3 L148.36,-37.45 P11,9 M44.6,50.21 L72.56,6.41"},
        // 2010: two storeys, two gate posts that lean inwards.
        {2010, 1.2f, .15f, {.58f, .96f, .39f, 1.13f, .04f},
            "P12,0 M0,33.57 L35.02,28.51 P7,9 L57.44,33.9 P7,3 L139.94,29.88 P14,4 L180,36.9 P9,0 M35.02,28.51 "
            "L22.58,-43.81 P3,9 M57.44,33.9 L63.26,-42.05 P4,3 M139.94,29.88 L120.38,-35.83 P12,7 M35.02,28.51 "
            "L42.15,57.31 P1,7 L138.87,56.02 P14,7 L139.94,29.88 P12,1 M42.15,57.31 L0,64.55 P1,14 "
            "M138.87,56.02 L180,63.08"},
        // 8030: a six-sided front; from its bend a line runs back along the side.
        {8030, 1.12f, 0, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,33.51 L24.88,30.99 P7,0 L37.05,10.6 P3,0 L16.8,-43.94 P12,7 M24.88,30.99 L93.65,59.73 "
            "P14,11 L147.41,39.69 P12,14 M93.65,59.73 L180,87.86 P14,4 M147.41,39.69 L180,44.56 P7,3 "
            "M37.05,10.6 L101.4,5.22 P11,3 L140.38,-4.91 P4,11 M147.41,39.69 L140.38,-4.91 P4,3 L147.71,-37.61 "
            "P11,7 M93.65,59.73 L101.4,5.22"},
        // 8031: 8030's frame; the rail is left on the right only.
        {8031, 1.12f, 0, {.58f, .945f, .39f, 1.13f, .04f},
            "P12,0 M0,36.76 L30.71,32.71 P7,0,2,0 L39.76,14.95 P3,0 L12.12,-43.96 P12,7,12,2 M30.71,32.71 "
            "L102.83,59.05 P14,11,14,2 L147.82,39.87 P12,14 M102.83,59.05 L180,82.39 P14,4 M147.82,39.87 "
            "L180,44.62 P4,11,4,2 M147.82,39.87 L140.69,-7.72 P4,3 L147.36,-37.61 S P7,3 M39.76,14.95 "
            "L101.46,5.39 P11,3 L140.69,-7.72 B S P11,7 M102.83,59.05 L101.46,5.39 B"},
        // 8040: a large square front and a rail over the arms.
        {8040, 1.15f, 0, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,35.04 L31.83,30.78 P7,0 L37.63,23.32 P9,0 L19.6,-43.98 P12,7 M31.83,30.78 L87.3,56.18 "
            "P14,7 L144.99,36.18 P12,14 M87.3,56.18 L0,88.19 P14,4 M144.99,36.18 L180,41.77 P7,9 M37.63,23.32 "
            "L70.31,23.81 P7,3 L138.98,17.61 P4,7 M144.99,36.18 L138.98,17.61 P4,3 L147.1,-37.85 P3,9 "
            "M70.31,23.81 L64.3,-42"},
        // 1080: a drum of bent sheets: a round hoop ahead and one behind, straight staves between them.
        {1080, 1.08f, .6f, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,33 C25,28.6 P7,0 C41.5,12 P3,0 C33.5,-41.2 P4,1 M180,50 C150.5,44.5 P4,7 C134,12 "
            "P4,3 C138,-31.2 P7,3 M41.5,12 L134,12 P12,7 M25,28.6 L57.75,55.5 P1,7 L150.5,44.5 "
            "P1,12 M0,69.86 L57.75,55.5"},
        // 1400: a hoop all round, high ahead and low behind; a round lid.
        {1400, 1, 1, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,31 C43.02,28.15 P7,3 C60,25.62 C113.99,15.13 P14,3 C120,14.02 C134,11.69 P14,4 "
            "C180,8 P1,12 M0,58 C47.95,57.68 P1,7 C91.54,56.99 C120.13,56.51 P1,14 C180,56 P0,3 "
            "M34.17,-40.95 A43,28.19,-0.4 P12,7 C47.95,57.68 P3,4 M138.5,-31.98 L134,11.68 P7,14 "
            "M114,15.12 L120.13,56.51"},
        // 4010: two storeys with a rounded belt that climbs over the arm.
        {4010, .98f, .15f, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,30 C34,33 P7,9 C64.49,38.94 P7,3 C95,45 C128.41,46.89 P14,4 C180,33 P9,0 M34,33 "
            "L38.33,-39.99 P3,9 M64.49,38.94 L71.47,-37.98 P4,3 M128.41,46.89 L140.66,-30.96 P12,7 M34,33 "
            "L45,61.37 P1,7 L137.49,60.27 P14,7 L128.41,46.89 P12,1 M45,61.37 L0,68.89 P1,14 "
            "M137.49,60.27 L180,67.17"},
        // 7010: a wide front that narrows to a ridge overhead.
        {7010, .92f, .15f, {.58f, 1.02f, .39f, 1.13f, .17f},
            "P12,0 M0,32.82 L38.2,26.86 P7,9 L74.17,34.03 P7,3 L140.03,30.69 P14,4 L180,37.76 P9,0 M38.2,26.86 "
            "L14.24,-44.88 P3,9 M74.17,34.03 L88.21,-40.97 P4,3 M140.03,30.69 L134.19,-34.94 P12,7 M38.2,26.86 "
            "L29.38,60.03 P1,7 L148.02,62.82 P14,7 L140.03,30.69 P12,1 M29.38,60.03 L0,63.32 P1,14 "
            "M148.02,62.82 L180,66.47"},
        // 8060: two storeys, the belt climbs from the front corner to the back.
        {8060, 1, .15f, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,33.75 L36,28.39 P7,9 L65.22,36.03 P7,3 L139.68,30.7 P14,4 L180,37.91 P9,0 M36,28.39 "
            "L20.07,-44.99 P3,9 M65.22,36.03 L79.84,-42.98 P4,3 M139.68,30.7 L130.83,-34.94 P12,7 M36,28.39 "
            "L41.11,64.83 P1,7 L140.79,62.63 P14,7 L139.68,30.7 P12,1 M41.11,64.83 L0,70.5 P1,14 M140.79,62.63 "
            "L180,68.15"},
        // 3010: one long line from the brow over the arm and round behind the head.
        {3010, .86f, .85f, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,31 C28.71,32.58 P12,7 C40,34 C73.39,43.05 P1,7 C95,52 C150.81,53.39 P1,4 "
            "C180,48.21 P7,0 M28.71,32.58 A41.17,-2.45,2.64 P3,0 C26.62,-41.36 P7,3 M41.17,-2.46 "
            "A149.22,19.15,-4.64 P4,7 M150.81,53.39 A149.22,19.13,-0.63 P4,3 C153.83,-33.89 P1,12 "
            "M0,80 C73.39,43.05"},
        // 5010: a round front like a shield.
        {5010, 1.05f, 1, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,38 C25.92,29.93 P7,0 C41,6 P3,0 A31.06,-41.4,4.98 P4,14 M180,55 C141.76,42.23 P4,7 "
            "C128,6 P4,3 A138.27,-31.52,-2.54 P7,3 M40.82,6.75 A128,6,-7.77 P12,7 M25.92,29.93 "
            "A73.17,61.43,1.62 P14,7 C141.76,42.23 P14,12 M0,88 C73.17,61.43"},
        // 6010: a hoop low on the brow and high over the arms.
        {6010, .95f, 1, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,28 C36.98,31.88 P12,9 C60,37.52 P12,3 C86.02,45.13 P1,3 C110,51.6 C124.02,54.64 "
            "P1,4 C180,60 P0,9 M32.08,-40.77 A37,31.9,-6.2 P9,3 M62.42,-38.99 A60,37.52,1.06 P3,4 "
            "M130.99,-31 A124,54.64,-1.68 P1,12 M0,78 C86.02,45.13"},
        // 8010: a level hoop and a halo overhead.
        {8010, .95f, 1, {.58f, 1.02f, .39f, 1.13f, .04f},
            "P12,0 M0,34 C46.02,34 P7,9 C60,34 C84,34 P7,3 C112.02,34 P14,3 C120,34 C132,34 P14,4 C180,34 "
            "P1,12 M0,60 C52.82,60.83 P1,7 C86.24,61.93 C113.53,62.85 P1,14 C180,64 P0,9 M27.17,-41.76 "
            "A46,34,-1.9 P12,7 C52.82,60.83 P3,9 M84,34 L86.16,-36 P3,4 M142.76,-30.94 L132,34 P7,14 "
            "M112,34 L113.53,62.85"},
        // 8020: one long line from the feet over the arm to the back.
        {8020, .88f, .85f, {.58f, .975f, .39f, 1.09f, .08f},
            "P0,3 M22.93,-44.1 A42.37,-8.96,-2.59 P0,7 C43,2 C44.91,17.25 P1,7 C56,36 C90,48 "
            "C121.41,48.21 P1,4 C180,48.4 P1,0 M0,34 C44.91,17.25 P7,3 M42.37,-8.97 A145,3,-3 P4,7 "
            "M121.41,48.21 A145.01,2.98,1.34 P4,3 C152.31,-33.96"},
        // 8070: a round visor and a wing from its shoulder to the back.
        {8070, .88f, .85f, {.58f, 1.02f, .39f, 1.01f, .42f},
            "P1,0 M0,34 C16.9,31.34 P7,0 C31,24 C36.07,19.03 P9,0 C42,-4 A29.8,-41.63,1.18 P7,9 "
            "M36.07,19.03 A71.05,31.4,0.62 P7,3 C144.02,9.2 P4,3 C150,4 A150.26,-32.92,8.12 P1,7 "
            "M16.9,31.34 A160.02,35.67,2.7 P4,1 M180,37.37 L160.02,35.67 P4,7 L144.02,9.2 P3,9 "
            "M71.05,31.4 A66.68,-37.88,3.91"},
    };
    static constexpr unsigned count=unsigned(std::size(rows));
    // Flat displays: the core is inside dot((x,y,z),p-eye)<1 for each of its
    // plates, seat metres from the fixed eye. x>0: the same on the left too.
    // Its lines are the edges between them. In the order of the rows.
    struct Plate { unsigned core; float x,y,z; };
    static constexpr Plate plates[]={
        {1010,0,.53517f,1.24922f},{1010,1.76979f,.12226f,.03784f},{1010,0,.48825f,-1.40641f},
        {1010,1.50561f,-.08534f,.21098f},{1010,1.63308f,.74692f,-.02985f},{1010,.50788f,1.28271f,.66463f},
        {1010,1.63347f,.74714f,-.03199f},{1010,0,1.59487f,.65575f},{1010,0,1.76724f,-.13434f},
        {1010,0,0,.92f},
        {1011,0,.54693f,1.24984f},{1011,0,1.22127f,.77797f},{1011,1.75393f,-.02168f,.1363f},
        {1011,0,.48996f,-1.40461f},{1011,1.71469f,.68309f,-.00299f},{1011,.53335f,.90553f,.78527f},
        {1011,1.72253f,.6883f,-.02358f},{1011,0,1.76207f,-.13329f},{1011,0,0,.92f},
        {2010,0,.50427f,1.25691f},{2010,0,1.73496f,.03995f},{2010,1.84292f,.24134f,-.0044f},
        {2010,0,-.49039f,-2.10354f},{2010,.94544f,1.32195f,.05209f},{2010,1.68951f,.2216f,.26051f},
        {2010,0,1.45653f,.62505f},{2010,0,1.34701f,-.72406f},{2010,0,0,.92f},
        {8030,0,.67512f,1.30736f},{8030,1.79402f,.02046f,.10666f},{8030,0,.45941f,-1.42722f},
        {8030,1.70582f,.74401f,.00367f},{8030,.85707f,1.25822f,.52377f},{8030,1.69231f,.75044f,-.05891f},
        {8030,0,1.75996f,.58914f},{8030,0,1.73147f,-.17437f},{8030,0,0,.92f},
        {8031,0,.87707f,1.37817f},{8031,1.8257f,.03208f,.15251f},{8031,0,.47171f,-1.41924f},
        {8031,1.72397f,.745f,-.01054f},{8031,.80702f,1.35756f,.53983f},{8031,1.7119f,.75073f,-.06658f},
        {8031,0,1.84496f,.65521f},{8031,0,1.73426f,-.17316f},{8031,0,0,.92f},
        {8040,0,.59252f,1.28139f},{8040,1.81006f,.11812f,-.01012f},{8040,0,.41808f,-1.45866f},
        {8040,1.42685f,.92973f,-.00212f},{8040,.78915f,1.34813f,.26173f},{8040,1.72719f,.13565f,.19848f},
        {8040,0,1.87232f,.38407f},{8040,0,1.88902f,-.14501f},{8040,0,0,.92f},
        {7010,0,.73706f,1.31996f},{7010,0,1.77087f,.1483f},{7010,1.81579f,.23473f,-.05764f},
        {7010,0,.03992f,-1.73037f},{7010,.84685f,1.53627f,.13835f},{7010,1.75474f,.17735f,.29971f},
        {7010,0,1.39542f,.89536f},{7010,0,1.41738f,-.66345f},{7010,0,0,.92f},
        {8060,0,.55491f,1.26807f},{8060,0,1.73912f,.05266f},{8060,1.8365f,.23153f,-.0176f},
        {8060,0,-.07513f,-1.81512f},{8060,.788f,1.48891f,.0716f},{8060,1.75099f,.18993f,.23987f},
        {8060,0,1.54241f,.60824f},{8060,0,1.47377f,-.60896f},{8060,0,0,.92f},
    };
    // The row of a core. Other base-game models take the one they derive from.
    static constexpr unsigned index(unsigned core) noexcept {
        switch(core){
        case 1410:case 1510: core=1400;break;
        case 3011:case 3310: core=3010;break;
        case 4110:case 4210: core=4010;break;
        case 6110: core=6010;break;
        default:break;
        }
        if(core) for(unsigned i=1;i<count;++i) if(rows[i].core==core) return i;
        return 0;
    }

    struct Dir {
        float x,y,z;
        friend Dir operator+(Dir a,Dir b) noexcept {return {a.x+b.x,a.y+b.y,a.z+b.z};}
        friend Dir operator-(Dir a,Dir b) noexcept {return {a.x-b.x,a.y-b.y,a.z-b.z};}
        friend Dir operator*(Dir a,float s) noexcept {return {a.x*s,a.y*s,a.z*s};}
    };
    static float dot(Dir a,Dir b) noexcept {return a.x*b.x+a.y*b.y+a.z*b.z;}
    static Dir cross(Dir a,Dir b) noexcept {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    static Dir unit(Dir a) noexcept {return a*(1/std::sqrt(dot(a,a)));}
    static Dir toward(float azimuth,float elevation) noexcept {
        const float a=azimuth*.01745329f,e=elevation*.01745329f;
        return {std::sin(a)*std::cos(e),std::sin(e),std::cos(a)*std::cos(e)};
    }
    // One part of a line: where the plane dot(n,d)=c cuts the directions, from
    // a to b, less than half way round. Left of the way is dot(n,d)>c.
    struct Part { Dir n; float c; Dir a,b; unsigned left,right,portLeft,portRight; bool one; };
    struct Parts { std::vector<Part> all; unsigned first[count+1]; };
    static const Parts& parts(){
        static const Parts made=[]{
            Parts out{};
            for(unsigned i=0;i<count;++i){out.first[i]=unsigned(out.all.size());read(rows[i].lines,out.all);}
            out.first[count]=unsigned(out.all.size());
            return out;
        }();
        return made;
    }
    // Seen from the seat: the whole width of a line, and of the faint light on
    // each side of it, radians.
    static constexpr float width=.30f*.01745329f,lip=.055f*.01745329f;
    // The fixed eye of the seat; the foot of the display, and how far it leans
    // back.
    static constexpr float eyeY=1.05f,eyeZ=-.28f,foot=.49f,rake=.27f;
    // Which plates a row has: the first one, and one past the last.
    struct Span { unsigned first,last; };
    static constexpr Span span(unsigned core) noexcept {
        Span s{};
        for(const Plate& q:plates){
            if(q.core==core){if(s.last==0) s.first=unsigned(&q-plates);s.last=unsigned(&q-plates)+1;}
        }
        return s;
    }
    // For the shader. Two float4 a row, five a part, each of the five in
    // an array of its own: the time of the compiler grows with the square of an array.
    // One a plate (left and right apart). A lean under 0: the plates, first*32+number.
    static std::string shader(){
        const Parts& p=parts();
        std::string s="static const float4 seamRows[]={";
        const auto add=[](std::string& to,float a,float b,float c,float d){
            char text[96];
            std::snprintf(text,sizeof(text),"float4(%.6f,%.6f,%.6f,%.6f),",double(a),double(b),double(c),double(d));
            to+=text;
        };
        const auto put=[&](float a,float b,float c,float d){ add(s,a,b,c,d); };
        unsigned plate=0;
        for(unsigned i=0;i<count;++i)
        {
            const auto& s_=rows[i].shape;
            const Span of=span(rows[i].core);
            unsigned sides=0;
            for(unsigned k=of.first;k<of.last;++k) sides+=plates[k].x>0?2:1;
            put(rows[i].wide*width*.5f,rows[i].round,float(p.first[i]*32+p.first[i+1]-p.first[i]),sides?-float(plate*32+sides):s_.lean);
            plate+=sides;
            put(1/s_.side,1/s_.ahead,1/s_.behind,1/s_.high);
        }
        s.back()='}';
        s+=";\n";
        std::string five[5];
        const char* names[5]={"seamLine","seamFrom","seamTo","seamHead","seamTail"};
        for(int i=0;i<5;++i) five[i]=std::string("static const float4 ")+names[i]+"[]={";
        for(const Part& q:p.all){
            // Scaled, so that dot(n,d)-c is the angle beside the line.
            const float k=1/std::sqrt(1-q.c*q.c);
            add(five[0],q.n.x*k,q.n.y*k,q.n.z*k,q.c*k);
            // Outside a plane through an end: past that end.
            const Dir from=cross(q.a,q.n),to=cross(q.n,q.b);
            add(five[1],from.x,from.y,from.z,float(q.left+16*q.right+256*(q.portLeft+16*q.portRight)+(q.one?65536:0)));
            add(five[2],to.x,to.y,to.z,0);
            add(five[3],q.a.x,q.a.y,q.a.z,0);
            add(five[4],q.b.x,q.b.y,q.b.z,0);
        }
        for(auto& f:five){ f.back()='}'; s+=f+";\n"; }
        s+="static const float4 seamPlates[]={";
        for(const auto& r:rows) for(const Plate& q:plates) if(q.core==r.core){
            put(q.x,q.y,q.z,0);
            if(q.x>0) put(-q.x,q.y,q.z,0);
        }
        s.back()='}';
        s+=";\nstatic const float seamLip=";
        char text[24];
        std::snprintf(text,sizeof(text),"%.6f;\n",double(lip));
        return s+text;
    }

    // The nearest line along a direction from the seat, as monitorPoint finds
    // it: angle to it, and the panel on this side of it.
    struct Nearest { float angle; unsigned panel; };
    static Nearest nearest(unsigned row,Dir d){
        const Parts& p=parts();
        const bool left=d.x<0;
        d.x=std::abs(d.x);
        float best=9;
        Nearest out{9,0};
        for(unsigned i=p.first[row];i<p.first[row+1];++i){
            const Part& q=p.all[i];
            if(left && q.one) continue;
            const float side=(dot(q.n,d)-q.c)/std::sqrt(1-q.c*q.c);
            const float past=std::max(dot(cross(q.a,q.n),d),dot(cross(q.n,q.b),d));
            const float apart=past>0?std::sqrt(std::max(0.f,2-2*std::max(dot(q.a,d),dot(q.b,d)))):std::abs(side);
            // Beyond the end that two parts share, the one that is more
            // square to the way there has the right side.
            const float score=apart+.05f*std::max(0.f,past);
            out.angle=std::min(out.angle,apart);
            if(score<best){best=score;out.panel=side>0?left?q.portLeft:q.left:left?q.portRight:q.right;}
        }
        return out;
    }

    // 0..1 inside the display of a row, more outside. As monitorFill.
    struct Point { float x,y,z; };
    static float fill(const Row& r,Point p) noexcept {
        const Span of=span(r.core);
        if(of.last){
            float most=0;
            for(unsigned k=of.first;k<of.last;++k) most=std::max(most,plates[k].x*std::abs(p.x)+plates[k].y*(p.y-eyeY)+plates[k].z*(p.z-eyeZ));
            return most;
        }
        const auto& s=r.shape;
        const float h=std::max(0.f,p.y-foot),u=h/s.high,q=p.z-eyeZ+rake*h;
        const float x=p.x/s.side,z=q/(q>0?s.ahead:s.behind);
        return x*x*x*x+z*z*z*z+s.lean*u+(1-s.lean)*u*u*u*u;
    }
    // Seat metres on it, along a direction from the seat.
    static Point on(const Row& r,Dir d) noexcept {
        float low=0,high=2.5f;
        for(int i=0;i<24;++i){
            const float m=.5f*(low+high);
            const Point p{d.x*m,eyeY+d.y*m,eyeZ+d.z*m};
            (fill(r,p)<1 && p.y>-.035f?low:high)=m;
        }
        return {d.x*low,eyeY+d.y*low,eyeZ+d.z*low};
    }
    // The way of an overhead spark (CockpitSparkMounts, right side): it starts
    // on the line nearest to the old mount, `x`=.24, and heads for the point
    // `x`=0, along that line towards the middle.
    static Point overhead(const Row& r,float x){
        const Parts& p=parts();
        const unsigned row=unsigned(&r-rows);
        const auto gap=[](Point a,Point b){return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);};
        constexpr int steps=32;
        const Point mount{.24f,1.521516f,.305209f};
        const Part* part{};
        int from=0;
        float best=9;
        for(unsigned i=p.first[row];i<p.first[row+1];++i) for(int k=0;k<=steps;++k){
            const float g=gap(on(r,along(p.all[i],float(k)/steps)),mount);
            if(g<best){best=g;part=&p.all[i];from=k;}
        }
        const Point start=on(r,along(*part,float(from)/steps));
        if(x!=0) return {x<0?-start.x:start.x,start.y,start.z};
        const auto run=[&](int way){
            Point end=start;
            for(int k=from+way;k>=0 && k<=steps && gap(end,start)<.24f;k+=way) end=on(r,along(*part,float(k)/steps));
            return end;
        };
        const Point a=run(-1),b=run(1);
        const float ga=gap(a,start),gb=gap(b,start);
        if(ga<.15f || gb<.15f) return ga<gb?b:a; // the longer way
        return a.x<b.x?a:b;
    }
    // The point of a part at 0..1 of its way.
    static Dir along(const Part& q,float f) noexcept {
        const Dir mid=q.n*q.c,u=q.a-mid,v=cross(q.n,u),w=q.b-mid;
        const float turn=std::atan2(dot(v,w),dot(u,w))*f;
        return mid+u*std::cos(turn)+v*std::sin(turn);
    }

private:
    static void read(const char* text,std::vector<Part>& out){
        Dir at{},way{};
        unsigned side[4]{};
        bool one=false,moved=false;
        for(const char* s=text;*s;){
            const char kind=*s++;
            float v[4]{};
            int given=0;
            const char* end=s;
            while(*end && *end!=' ') ++end;
            for(;given<4 && s<end;++given){s=std::from_chars(s,end,v[given]).ptr;if(s<end) ++s;}
            s=*end?end+1:end;
            switch(kind){
            case 'P':
                for(int i=0;i<2;++i){
                    const unsigned n=side[i]=unsigned(v[i]);
                    side[i+2]=given>2?unsigned(v[i+2]):n>1?n&~1u:n;
                }
                continue;
            case 'S': one=true;continue;
            case 'B': one=false;continue;
            case 'M': at=toward(v[0],v[1]);moved=true;continue;
            default: break;
            }
            const Dir to=toward(v[0],v[1]);
            Part q{unit(cross(at,to)),0,at,to,side[0],side[1],side[2],side[3],one};
            if(kind=='C' || kind=='A'){
                // Another direction in the plane of the round line: the way it
                // starts, or from `at` to the middle of the bulge.
                Dir with=moved?Dir{1,0,0}:way;
                if(kind=='A'){
                    const float s_=v[2]*.01745329f;
                    with=unit(at+to)*std::cos(s_)+q.n*std::sin(s_)-at;
                }
                q.n=unit(cross(with,to-at));
                if(dot(cross(q.n,at),with)<0) q.n=q.n*-1;
                q.c=dot(q.n,at);
            }
            out.push_back(q);
            at=to;
            way=unit(cross(q.n,to));
            moved=false;
        }
    }
};
} // namespace ac6
