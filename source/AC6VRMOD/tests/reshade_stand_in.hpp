#pragma once
// A ReShade device and command list that do nothing, for tests of code that is handed one. Written by a script from
// reshade_api_device.hpp (every pure virtual, in its order); a test overrides the few it looks at.
#include <reshade.hpp>
#include <cstring>
#include <map>
#include <string>

namespace standin {
using namespace reshade::api;

// What both keep for their users, by the GUID.
template <class Base>
struct Kept : Base {
    std::map<std::string, uint64_t> data;
    static std::string key(const uint8_t* guid) { return {reinterpret_cast<const char*>(guid), 16}; }
    void get_private_data(const uint8_t guid[16], uint64_t* out) const override { const auto at = data.find(key(guid)); *out = at == data.end() ? 0 : at->second; }
    void set_private_data(const uint8_t guid[16], const uint64_t value) override { data[key(guid)] = value; }
};

struct Device : Kept<device> {
    uint64_t get_native() const override { return {}; }
    device_api get_api() const override { return {}; }
    bool check_capability(device_caps) const override { return {}; }
    bool check_format_support(format, resource_usage) const override { return {}; }
    bool create_sampler(const sampler_desc &, sampler *) override { return {}; }
    void destroy_sampler(sampler) override {}
    bool create_resource(const resource_desc &, const subresource_data *, resource_usage, resource *, void **) override { return {}; }
    void destroy_resource(resource) override {}
    resource_desc get_resource_desc(resource) const override { return {}; }
    bool create_resource_view(resource, resource_usage, const resource_view_desc &, resource_view *) override { return {}; }
    void destroy_resource_view(resource_view) override {}
    resource get_resource_from_view(resource_view) const override { return {}; }
    resource_view_desc get_resource_view_desc(resource_view) const override { return {}; }
    bool map_buffer_region(resource, uint64_t, uint64_t, map_access, void **) override { return {}; }
    void unmap_buffer_region(resource) override {}
    bool map_texture_region(resource, uint32_t, const subresource_box *, map_access, subresource_data *) override { return {}; }
    void unmap_texture_region(resource, uint32_t) override {}
    void update_buffer_region(const void *, resource, uint64_t, uint64_t) override {}
    void update_texture_region(const subresource_data &, resource, uint32_t, const subresource_box *) override {}
    bool create_pipeline(pipeline_layout, uint32_t, const pipeline_subobject *, pipeline *) override { return {}; }
    void destroy_pipeline(pipeline) override {}
    bool create_pipeline_layout(uint32_t, const pipeline_layout_param *, pipeline_layout *) override { return {}; }
    void destroy_pipeline_layout(pipeline_layout) override {}
    bool allocate_descriptor_tables(uint32_t, pipeline_layout, uint32_t, descriptor_table *) override { return {}; }
    void free_descriptor_tables(uint32_t, const descriptor_table *) override {}
    void get_descriptor_heap_offset(descriptor_table, uint32_t, uint32_t, descriptor_heap *, uint32_t *) const override {}
    void copy_descriptor_tables(uint32_t, const descriptor_table_copy *) override {}
    void update_descriptor_tables(uint32_t, const descriptor_table_update *) override {}
    bool create_query_heap(query_type, uint32_t, query_heap *) override { return {}; }
    void destroy_query_heap(query_heap) override {}
    bool get_query_heap_results(query_heap, query_type, uint32_t, uint32_t, void *, uint32_t) override { return {}; }
    void set_resource_name(resource, const char *) override {}
    void set_resource_view_name(resource_view, const char *) override {}
    bool create_fence(uint64_t, fence_flags, fence *, void **) override { return {}; }
    void destroy_fence(fence) override {}
    uint64_t get_completed_fence_value(fence) const override { return {}; }
    bool wait(fence, uint64_t, uint64_t) override { return {}; }
    bool signal(fence, uint64_t) override { return {}; }
    bool get_property(device_properties, void *) const override { return {}; }
    uint64_t get_resource_view_gpu_address(resource_view) const override { return {}; }
    void get_acceleration_structure_size(acceleration_structure_type, acceleration_structure_build_flags, uint32_t, const acceleration_structure_build_input *, uint64_t *, uint64_t *, uint64_t *) const override {}
    bool get_pipeline_shader_group_handles(pipeline, uint32_t, uint32_t, void *) override { return {}; }
};

struct List : Kept<command_list> {
    uint64_t get_native() const override { return {}; }
    device * get_device() override { return {}; }
    void barrier(uint32_t, const resource *, const resource_usage *, const resource_usage *) override {}
    void end_render_pass() override {}
    void bind_pipeline(pipeline_stage, pipeline) override {}
    void bind_pipeline_states(uint32_t, const dynamic_state *, const uint32_t *) override {}
    void bind_viewports(uint32_t, uint32_t, const viewport *) override {}
    void bind_scissor_rects(uint32_t, uint32_t, const rect *) override {}
    void push_constants(shader_stage, pipeline_layout, uint32_t, uint32_t, uint32_t, const void *) override {}
    void push_descriptors(shader_stage, pipeline_layout, uint32_t, const descriptor_table_update &) override {}
    void bind_index_buffer(resource, uint64_t, uint32_t) override {}
    void bind_vertex_buffers(uint32_t, uint32_t, const resource *, const uint64_t *, const uint32_t *) override {}
    void bind_stream_output_buffers(uint32_t, uint32_t, const resource *, const uint64_t *, const uint64_t *, const resource *, const uint64_t *) override {}
    void draw(uint32_t, uint32_t, uint32_t, uint32_t) override {}
    void draw_indexed(uint32_t, uint32_t, uint32_t, int32_t, uint32_t) override {}
    void dispatch(uint32_t, uint32_t, uint32_t) override {}
    void draw_or_dispatch_indirect(indirect_command, resource, uint64_t, uint32_t, uint32_t) override {}
    void copy_resource(resource, resource) override {}
    void copy_buffer_region(resource, uint64_t, resource, uint64_t, uint64_t) override {}
    void copy_buffer_to_texture(resource, uint64_t, uint32_t, uint32_t, resource, uint32_t, const subresource_box *) override {}
    void copy_texture_region(resource, uint32_t, const subresource_box *, resource, uint32_t, const subresource_box *, filter_mode) override {}
    void copy_texture_to_buffer(resource, uint32_t, const subresource_box *, resource, uint64_t, uint32_t, uint32_t) override {}
    void resolve_texture_region(resource, uint32_t, const subresource_box *, resource, uint32_t, uint32_t, uint32_t, uint32_t, format) override {}
    void clear_depth_stencil_view(resource_view, const float *, const uint8_t *, uint32_t, const rect *) override {}
    void clear_render_target_view(resource_view, const float*, uint32_t, const rect *) override {}
    void clear_unordered_access_view_uint(resource_view, const uint32_t*, uint32_t, const rect *) override {}
    void clear_unordered_access_view_float(resource_view, const float*, uint32_t, const rect *) override {}
    void generate_mipmaps(resource_view) override {}
    void begin_query(query_heap, query_type, uint32_t) override {}
    void end_query(query_heap, query_type, uint32_t) override {}
    void copy_query_heap_results(query_heap, query_type, uint32_t, uint32_t, resource, uint64_t, uint32_t) override {}
    void begin_debug_event(const char *, const float*) override {}
    void end_debug_event() override {}
    void insert_debug_marker(const char *, const float*) override {}
    void dispatch_mesh(uint32_t, uint32_t, uint32_t) override {}
    void dispatch_rays(resource, uint64_t, uint64_t, resource, uint64_t, uint64_t, uint64_t, resource, uint64_t, uint64_t, uint64_t, resource, uint64_t, uint64_t, uint64_t, uint32_t, uint32_t, uint32_t) override {}
    void copy_acceleration_structure(resource_view, resource_view, acceleration_structure_copy_mode) override {}
    void build_acceleration_structure(acceleration_structure_type, acceleration_structure_build_flags, uint32_t, const acceleration_structure_build_input *, resource, uint64_t, resource_view, resource_view, acceleration_structure_build_mode) override {}
    void query_acceleration_structures(uint32_t, const resource_view *, query_heap, query_type, uint32_t) override {}
    void update_buffer_region(const void *, resource, uint64_t, uint64_t) override {}
    void update_texture_region(const subresource_data &, resource, uint32_t, const subresource_box *) override {}
    void begin_render_pass2(uint32_t, const render_pass_render_target_desc *, const render_pass_depth_stencil_desc *, render_pass_flags) override {}
    void bind_descriptor_tables2(shader_stage, pipeline_layout, uint32_t, uint32_t, const descriptor_table *, uint32_t, const uint32_t *) override {}
};
} // namespace standin
