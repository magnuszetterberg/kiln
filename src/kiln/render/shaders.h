#pragma once

#include <cstddef>
#include <cstdint>

namespace kiln {

// SPIR-V compiled from src/kiln/render/shaders at build time.
struct ShaderCode {
    const char* name;
    const uint32_t* words;
    size_t size;  // in bytes
};

namespace shaders {

ShaderCode gbuffer_vert();
ShaderCode gbuffer_frag();
ShaderCode fullscreen_vert();
ShaderCode lighting_frag();
ShaderCode lighting_area_frag();
ShaderCode present_frag();
ShaderCode tonemap_frag();
ShaderCode occlusion_frag();
ShaderCode occlusion_blur_frag();
ShaderCode shadow_vert();
ShaderCode gbuffer_cutout_frag();
ShaderCode shadow_cutout_vert();
ShaderCode shadow_cutout_frag();
ShaderCode glass_back_frag();
ShaderCode transparent_frag();
ShaderCode transparent_resolve_frag();
ShaderCode probe_blend_comp();
ShaderCode probe_capture_frag();
ShaderCode probe_capture_vert();
ShaderCode probe_clear_frag();
ShaderCode probe_clear_vert();
ShaderCode probe_relight_comp();
ShaderCode temporal_comp();
ShaderCode small_depth_comp();
ShaderCode reflection_trace_comp();
ShaderCode reflection_filter_comp();
ShaderCode bloom_shrink_comp();
ShaderCode lens_blur_comp();
ShaderCode lens_combine_comp();
ShaderCode lens_motion_comp();
ShaderCode lens_shrink_comp();
ShaderCode lens_tiles_comp();
ShaderCode mirror_vert();
ShaderCode mirror_frag();
ShaderCode mirror_finish_comp();
ShaderCode shadow_tiles_comp();
ShaderCode shadow_tiles_agree_comp();
ShaderCode shadow_edges_comp();
ShaderCode shadow_tiles_water_comp();
ShaderCode shadow_edges_water_comp();
ShaderCode shafts_comp();
ShaderCode deform_comp();
ShaderCode fluid_pour_comp();
ShaderCode fluid_count_comp();
ShaderCode fluid_mark_comp();
ShaderCode fluid_list_comp();
ShaderCode fluid_solids_comp();
ShaderCode fluid_gather_comp();
ShaderCode fluid_pull_comp();
ShaderCode fluid_balance_comp();
ShaderCode fluid_press_comp();
ShaderCode fluid_push_comp();
ShaderCode fluid_move_comp();
ShaderCode fluid_drop_vert();
ShaderCode fluid_drop_frag();
ShaderCode fluid_light_frag();
ShaderCode fluid_light_area_frag();
ShaderCode fluid_behind_comp();
ShaderCode fluid_slope_comp();
ShaderCode fluid_smooth_comp();
ShaderCode fluid_surface_frag();
ShaderCode swarm_glow_frag();
ShaderCode swarm_solid_rich_frag();
ShaderCode swarm_solid_frag();
ShaderCode swarm_glow_vert();
ShaderCode swarm_solid_vert();
ShaderCode exposure_comp();
ShaderCode sky_paint_comp();
ShaderCode cloud_shade_comp();
ShaderCode clouds_comp();
ShaderCode cloud_blend_comp();
ShaderCode cloud_noise_comp();
ShaderCode air_view_comp();
ShaderCode air_bounce_comp();
ShaderCode air_through_comp();
ShaderCode water_inside_frag();
ShaderCode water_frag();
ShaderCode water_vert();
ShaderCode foam_lace_comp();
ShaderCode waves_foam_comp();
ShaderCode waves_rows_comp();
ShaderCode waves_columns_comp();
ShaderCode waves_shrink_comp();
ShaderCode ripples_push_comp();
ShaderCode ripples_move_comp();
ShaderCode probe_move_comp();
ShaderCode skin_frag();
ShaderCode lighting_rich_frag();
ShaderCode gbuffer_rich_cutout_frag();
ShaderCode gbuffer_rich_frag();
ShaderCode cull_comp();
ShaderCode cull_copies_comp();
ShaderCode grow_copies_comp();
ShaderCode pyramid_comp();
ShaderCode particle_vert();
ShaderCode particle_frag();
ShaderCode bloom_grow_comp();
ShaderCode sky_project_comp();
ShaderCode sky_blend_comp();
ShaderCode sky_filter_comp();
ShaderCode ui_vert();
ShaderCode ui_frag();

}  // namespace shaders
}  // namespace kiln
