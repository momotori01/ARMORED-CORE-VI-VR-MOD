#pragma once
#include "stereo.hpp"
// The hand of the pilot's body (PLT02) around the stick of stick.ac6mesh. Made by tools/prepare_stick.py (body_fit),
// which fits the joints to the surface of the stick: do not edit by hand. For the right hand, in metres. The left is its
// mirror image. Turns are rotation vectors in the space of the rest mesh, each about the pivot of its joint.
// The forefinger (the first row of turns, the last of moves) is not from there any more: it is fitted for Pilot::straightened (BACKLOG 189).
namespace ac6::stickhand {
// The wrist from the contact point, and the axes of the palm: outward, up, forward.
constexpr Vec wrist{0.019574f,-0.012614f,-0.072333f};
constexpr Vec palm[3]={{0.683538f,-0.009178f,0.729861f},{0.720017f,0.172627f,-0.672147f},{-0.119824f,0.984945f,0.124605f}};
// Index, middle, ring, little finger, thumb: base to tip.
constexpr Vec turns[5][3]={
    {{-0.107216f,-0.113148f,-0.084025f},{0.f,0.f,-0.878375f},{0.f,0.f,-0.590925f}},
    {{-0.083379f,-0.078858f,-0.748724f},{0.f,0.f,-1.160375f},{0.f,0.f,-0.493659f}},
    {{-0.07753f,-0.079734f,-0.780376f},{0.f,0.f,-0.70569f},{0.f,0.f,-0.574557f}},
    {{-0.166283f,-0.179506f,-0.443172f},{0.f,0.f,-0.658912f},{0.f,0.f,-0.405309f}},
    {{0.458861f,-0.451306f,-0.233173f},{-0.169289f,-0.153423f,0.205347f},{-0.330808f,-0.039895f,0.23956f}}};
// What the thumb adds for the hat to the right, up and pressed, for A and for B, and the index for the trigger.
constexpr Vec moves[6][3]={
    {{0.082819f,-0.06003f,0.085872f},{-0.080753f,-0.009739f,0.058478f},{-0.021636f,-0.002609f,0.015668f}},
    {{-0.109145f,0.081861f,-0.053427f},{0.097699f,0.011782f,-0.07075f},{-0.007246f,-0.000874f,0.005247f}},
    {{0.006127f,0.008135f,0.00288f},{-0.004747f,-0.000572f,0.003437f},{0.016524f,0.001993f,-0.011966f}},
    {{0.011426f,0.03111f,0.250321f},{-0.125088f,-0.015086f,0.090584f},{0.524229f,0.063222f,-0.379628f}},
    {{-0.134486f,0.081548f,0.064107f},{0.050331f,0.00607f,-0.036448f},{0.138415f,0.016693f,-0.100235f}},
    {{0.003603f,0.003005f,-0.007243f},{0.f,0.f,-0.019781f},{0.f,0.f,-0.082316f}}};
// The root of the thumb gives way as well, and the thumb rises over the hat on the way to a button.
constexpr Vec shifts[5]={{0.f,0.f,0.f},{0.f,0.f,0.f},{0.f,0.f,0.f},{-0.002612f,0.006392f,-0.003222f},{0.000968f,-0.012459f,0.01345f}};
constexpr Vec lift{-0.003094f,0.003293f,0.00214f};
}
