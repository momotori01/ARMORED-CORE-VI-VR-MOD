#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

namespace ac6 {
// AC6CAB03 metres in the same fixed seat frame as monitorSeams. Never
// substitute eye-relative positions, player world positions or screen pixels.
struct CockpitSparkMounts {
    // Ahead of the pilot; then the lines between the panels beside, over and behind the head; the wall beside the feet.
    enum class Site { SideGap, MonitorFoot, UpperSeam, Wall, WallHigh, RoofAhead, Roof, Behind, Footwell };
    static constexpr bool ahead(Site s) noexcept {return s<=Site::UpperSeam;}
    // Parts of the cabin: ahead, a side, above, behind, below.
    static constexpr int zone(Site s) noexcept {
        return ahead(s)?0:s<=Site::WallHigh?1:s<=Site::Roof?2:s==Site::Behind?3:4;
    }
    static constexpr float often(Site s) noexcept {return s==Site::RoofAhead?1.3f:s==Site::Behind?.8f:s==Site::Footwell?.5f:1.f;}
    // From the seat, degrees to the side and up: the line nearest to that on each core is the place (SparkFx::follow).
    static constexpr std::array<std::array<float,2>,5> seams{{{78,2},{62,28},{28,62},{88,60},{130,46}}};
    struct Point { float x,y,z; };
    struct Mount { Site site; Point pos; };

    // Side trim next to the bank of thin runs, shared console/display edge,
    // and the forward arch on the sloping overhead panel (monitor.hpp).
    static constexpr std::array<Mount,18> sites{{
        {Site::SideGap,     {-.325814f,.506227f,.385250f}},
        {Site::MonitorFoot, { .303311f,.515245f,.517319f}},
        {Site::UpperSeam,   {-.240000f,1.521516f,.305209f}},
        {Site::SideGap,     { .325814f,.506227f,.385250f}},
        {Site::MonitorFoot, {-.303311f,.515245f,.517319f}},
        {Site::UpperSeam,   { .240000f,1.521516f,.305209f}},
        // On the lines of the first row of MonitorSeams.
        {Site::Wall,        {-.565f,1.061f,-.064f}},{Site::Wall,     {.565f,1.061f,-.064f}},
        {Site::WallHigh,    {-.516f,1.343f,-.076f}},{Site::WallHigh, {.516f,1.343f,-.076f}},
        {Site::RoofAhead,   {-.133f,1.597f,-.050f}},{Site::RoofAhead,{.133f,1.597f,-.050f}},
        {Site::Roof,        {-.235f,1.609f,-.267f}},{Site::Roof,     {.235f,1.609f,-.267f}},
        {Site::Behind,      {-.375f,1.565f,-.610f}},{Site::Behind,   {.375f,1.565f,-.610f}},
        {Site::Footwell,    {-.331f,.262f,.300f}},  {Site::Footwell, {.331f,.262f,.300f}}
    }};

    // Check once on the original cockpit vertices, before modifying parts
    // or appending other geometry. No texture or geometry is retained.
    template<class Vertex>
    static bool matches(std::span<const Vertex> mesh) noexcept {
        if(mesh.size()!=190914) return false;
        auto matchesVertex=[&](std::size_t index,float part,Point p){
            const auto& v=mesh[index];
            return v.part==part && std::abs(v.pos.x-p.x)<.00001f &&
                   std::abs(v.pos.y-p.y)<.00001f && std::abs(v.pos.z-p.z)<.00001f;
        };
        return matchesVertex(18201,0,sites[0].pos) && matchesVertex(45405,0,sites[3].pos) &&
               matchesVertex(103202,0,{-.329930f,.502128f,.384289f}) &&
               matchesVertex(105796,0,{ .329930f,.502128f,.384289f}) &&
               matchesVertex(177624,5,sites[4].pos) && matchesVertex(190241,6,sites[4].pos) &&
               matchesVertex(178731,5,sites[1].pos) && matchesVertex(190240,6,sites[1].pos);
    }
};
} // namespace ac6
