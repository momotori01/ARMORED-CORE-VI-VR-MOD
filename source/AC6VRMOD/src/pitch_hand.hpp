#pragma once
#include "stereo.hpp"
// The hand of the pilot's body (PLT02) round the lever PITCH LOCK. Fitted to the surfaces of the lever and of the panel under it
// (build/tmp/ws-stick/42n-grip/clasp.py), for a pilot of 170 cm: do not edit by hand. The right hand; the left is its mirror image.
namespace ac6::pitchhand {
// The middle of what it holds, metres from the axis of the lever: along the panel, and out of it.
constexpr float along=-0.01f,high=0.092f;
// The same place in the hand, from the origin of the glove: outward, up, forward. Of the hand of 190 cm.
constexpr Vec between{-0.041846f,0.00254f,0.041933f};
// Outward, up and forward of the hand, with the lever down: to the right, along the panel, out of it.
constexpr Vec hand[3]={{0.425019f,0.485866f,0.76373f},{-0.408484f,0.855882f,-0.31717f},{0.807775f,0.177168f,-0.562234f}};
// Index, middle, ring, little finger, thumb, base to tip: rotation vectors in the space of the rest mesh, each about its joint. The index is for
// Pilot::straightened (BACKLOG 189).
constexpr Vec turns[5][3]={
    {{0.156529f,0.235151f,-0.435701f},{0.f,0.f,-0.584545f},{0.f,0.f,-0.245521f}},
    {{0.099791f,0.094381f,-0.669444f},{0.f,0.f,-0.515612f},{0.f,0.f,-0.166736f}},
    {{-0.118728f,-0.122104f,-0.610022f},{0.f,0.f,-0.543506f},{0.f,0.f,-0.334135f}},
    {{0.016177f,0.017463f,-0.95f},{0.f,0.f,-1.733966f},{0.f,0.f,-1.056301f}},
    {{0.717327f,-0.014088f,-0.354068f},{-0.10718f,0.133385f,-0.055795f},{-0.202151f,0.103301f,0.278461f}}};
// The two bends of the glove without a body.
constexpr float index=.40f,rest=.42f;
}
