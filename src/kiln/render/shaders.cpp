#include "kiln/render/shaders.h"

#include "shaders/air_bounce.comp.h"
#include "shaders/air_through.comp.h"
#include "shaders/air_view.comp.h"
#include "shaders/bloom_grow.comp.h"
#include "shaders/bloom_shrink.comp.h"
#include "shaders/cloud_blend.comp.h"
#include "shaders/cloud_noise.comp.h"
#include "shaders/cloud_shade.comp.h"
#include "shaders/clouds.comp.h"
#include "shaders/cull.comp.h"
#include "shaders/cull_copies.comp.h"
#include "shaders/deform.comp.h"
#include "shaders/exposure.comp.h"
#include "shaders/foam_lace.comp.h"
#include "shaders/fullscreen.vert.h"
#include "shaders/gbuffer.frag.h"
#include "shaders/gbuffer.vert.h"
#include "shaders/gbuffer_cutout.frag.h"
#include "shaders/gbuffer_rich.frag.h"
#include "shaders/gbuffer_rich_cutout.frag.h"
#include "shaders/glass_back.frag.h"
#include "shaders/grow_copies.comp.h"
#include "shaders/lens_blur.comp.h"
#include "shaders/lens_combine.comp.h"
#include "shaders/lens_motion.comp.h"
#include "shaders/lens_shrink.comp.h"
#include "shaders/lens_tiles.comp.h"
#include "shaders/lighting.frag.h"
#include "shaders/lighting_area.frag.h"
#include "shaders/lighting_rich.frag.h"
#include "shaders/mirror.frag.h"
#include "shaders/mirror.vert.h"
#include "shaders/mirror_finish.comp.h"
#include "shaders/occlusion.frag.h"
#include "shaders/occlusion_blur.frag.h"
#include "shaders/particle.frag.h"
#include "shaders/particle.vert.h"
#include "shaders/present.frag.h"
#include "shaders/probe_blend.comp.h"
#include "shaders/probe_capture.frag.h"
#include "shaders/probe_capture.vert.h"
#include "shaders/probe_clear.frag.h"
#include "shaders/probe_clear.vert.h"
#include "shaders/probe_move.comp.h"
#include "shaders/probe_relight.comp.h"
#include "shaders/pyramid.comp.h"
#include "shaders/reflection_depth.comp.h"
#include "shaders/reflection_filter.comp.h"
#include "shaders/reflection_trace.comp.h"
#include "shaders/shadow.vert.h"
#include "shaders/shadow_cutout.frag.h"
#include "shaders/shadow_cutout.vert.h"
#include "shaders/shadow_edges.comp.h"
#include "shaders/shadow_edges_water.comp.h"
#include "shaders/shadow_tiles.comp.h"
#include "shaders/shadow_tiles_agree.comp.h"
#include "shaders/shadow_tiles_water.comp.h"
#include "shaders/shafts.comp.h"
#include "shaders/skin.frag.h"
#include "shaders/sky_blend.comp.h"
#include "shaders/sky_filter.comp.h"
#include "shaders/sky_paint.comp.h"
#include "shaders/sky_project.comp.h"
#include "shaders/swarm_glow.frag.h"
#include "shaders/swarm_glow.vert.h"
#include "shaders/swarm_solid.frag.h"
#include "shaders/swarm_solid.vert.h"
#include "shaders/swarm_solid_rich.frag.h"
#include "shaders/temporal.comp.h"
#include "shaders/tonemap.frag.h"
#include "shaders/transparent.frag.h"
#include "shaders/transparent_resolve.frag.h"
#include "shaders/ui.frag.h"
#include "shaders/ui.vert.h"
#include "shaders/water.frag.h"
#include "shaders/water.vert.h"
#include "shaders/water_inside.frag.h"
#include "shaders/waves_columns.comp.h"
#include "shaders/waves_foam.comp.h"
#include "shaders/waves_rows.comp.h"
#include "shaders/waves_shrink.comp.h"

namespace kiln::shaders {

ShaderCode gbuffer_vert() {
    return {"gbuffer.vert", k_gbuffer_vert, sizeof(k_gbuffer_vert)};
}
ShaderCode gbuffer_frag() {
    return {"gbuffer.frag", k_gbuffer_frag, sizeof(k_gbuffer_frag)};
}
ShaderCode fullscreen_vert() {
    return {"fullscreen.vert", k_fullscreen_vert, sizeof(k_fullscreen_vert)};
}
ShaderCode lighting_frag() {
    return {"lighting.frag", k_lighting_frag, sizeof(k_lighting_frag)};
}
ShaderCode lighting_area_frag() {
    return {"lighting_area.frag", k_lighting_area_frag, sizeof(k_lighting_area_frag)};
}
ShaderCode present_frag() {
    return {"present.frag", k_present_frag, sizeof(k_present_frag)};
}
ShaderCode tonemap_frag() {
    return {"tonemap.frag", k_tonemap_frag, sizeof(k_tonemap_frag)};
}
ShaderCode occlusion_frag() {
    return {"occlusion.frag", k_occlusion_frag, sizeof(k_occlusion_frag)};
}
ShaderCode occlusion_blur_frag() {
    return {"occlusion_blur.frag", k_occlusion_blur_frag, sizeof(k_occlusion_blur_frag)};
}
ShaderCode shadow_vert() {
    return {"shadow.vert", k_shadow_vert, sizeof(k_shadow_vert)};
}
ShaderCode gbuffer_cutout_frag() {
    return {"gbuffer_cutout.frag", k_gbuffer_cutout_frag, sizeof(k_gbuffer_cutout_frag)};
}
ShaderCode shadow_cutout_vert() {
    return {"shadow_cutout.vert", k_shadow_cutout_vert, sizeof(k_shadow_cutout_vert)};
}
ShaderCode shadow_cutout_frag() {
    return {"shadow_cutout.frag", k_shadow_cutout_frag, sizeof(k_shadow_cutout_frag)};
}
ShaderCode glass_back_frag() {
    return {"glass_back.frag", k_glass_back_frag, sizeof(k_glass_back_frag)};
}

ShaderCode transparent_frag() {
    return {"transparent.frag", k_transparent_frag, sizeof(k_transparent_frag)};
}
ShaderCode transparent_resolve_frag() {
    return {"transparent_resolve.frag", k_transparent_resolve_frag,
            sizeof(k_transparent_resolve_frag)};
}
ShaderCode sky_project_comp() {
    return {"sky_project.comp", k_sky_project_comp, sizeof(k_sky_project_comp)};
}
ShaderCode probe_blend_comp() {
    return {"probe_blend.comp", k_probe_blend_comp, sizeof(k_probe_blend_comp)};
}
ShaderCode probe_capture_frag() {
    return {"probe_capture.frag", k_probe_capture_frag, sizeof(k_probe_capture_frag)};
}
ShaderCode probe_capture_vert() {
    return {"probe_capture.vert", k_probe_capture_vert, sizeof(k_probe_capture_vert)};
}
ShaderCode probe_clear_frag() {
    return {"probe_clear.frag", k_probe_clear_frag, sizeof(k_probe_clear_frag)};
}
ShaderCode probe_clear_vert() {
    return {"probe_clear.vert", k_probe_clear_vert, sizeof(k_probe_clear_vert)};
}
ShaderCode probe_relight_comp() {
    return {"probe_relight.comp", k_probe_relight_comp, sizeof(k_probe_relight_comp)};
}
ShaderCode temporal_comp() {
    return {"temporal.comp", k_temporal_comp, sizeof(k_temporal_comp)};
}

ShaderCode reflection_depth_comp() {
    return {"reflection_depth.comp", k_reflection_depth_comp, sizeof(k_reflection_depth_comp)};
}

ShaderCode reflection_trace_comp() {
    return {"reflection_trace.comp", k_reflection_trace_comp, sizeof(k_reflection_trace_comp)};
}

ShaderCode reflection_filter_comp() {
    return {"reflection_filter.comp", k_reflection_filter_comp, sizeof(k_reflection_filter_comp)};
}

ShaderCode particle_vert() {
    return {"particle.vert", k_particle_vert, sizeof(k_particle_vert)};
}
ShaderCode particle_frag() {
    return {"particle.frag", k_particle_frag, sizeof(k_particle_frag)};
}
ShaderCode cull_comp() {
    return {"cull.comp", k_cull_comp, sizeof(k_cull_comp)};
}

ShaderCode cull_copies_comp() {
    return {"cull_copies.comp", k_cull_copies_comp, sizeof(k_cull_copies_comp)};
}
ShaderCode grow_copies_comp() {
    return {"grow_copies.comp", k_grow_copies_comp, sizeof(k_grow_copies_comp)};
}

ShaderCode pyramid_comp() {
    return {"pyramid.comp", k_pyramid_comp, sizeof(k_pyramid_comp)};
}

ShaderCode gbuffer_rich_frag() {
    return {"gbuffer_rich.frag", k_gbuffer_rich_frag, sizeof(k_gbuffer_rich_frag)};
}

ShaderCode gbuffer_rich_cutout_frag() {
    return {"gbuffer_rich_cutout.frag", k_gbuffer_rich_cutout_frag,
            sizeof(k_gbuffer_rich_cutout_frag)};
}

ShaderCode lighting_rich_frag() {
    return {"lighting_rich.frag", k_lighting_rich_frag, sizeof(k_lighting_rich_frag)};
}

ShaderCode skin_frag() {
    return {"skin.frag", k_skin_frag, sizeof(k_skin_frag)};
}

ShaderCode probe_move_comp() {
    return {"probe_move.comp", k_probe_move_comp, sizeof(k_probe_move_comp)};
}

ShaderCode waves_rows_comp() {
    return {"waves_rows.comp", k_waves_rows_comp, sizeof(k_waves_rows_comp)};
}

ShaderCode waves_columns_comp() {
    return {"waves_columns.comp", k_waves_columns_comp, sizeof(k_waves_columns_comp)};
}

ShaderCode waves_shrink_comp() {
    return {"waves_shrink.comp", k_waves_shrink_comp, sizeof(k_waves_shrink_comp)};
}

ShaderCode foam_lace_comp() {
    return {"foam_lace.comp", k_foam_lace_comp, sizeof(k_foam_lace_comp)};
}

ShaderCode waves_foam_comp() {
    return {"waves_foam.comp", k_waves_foam_comp, sizeof(k_waves_foam_comp)};
}

ShaderCode water_vert() {
    return {"water.vert", k_water_vert, sizeof(k_water_vert)};
}

ShaderCode water_frag() {
    return {"water.frag", k_water_frag, sizeof(k_water_frag)};
}

ShaderCode water_inside_frag() {
    return {"water_inside.frag", k_water_inside_frag, sizeof(k_water_inside_frag)};
}

ShaderCode air_through_comp() {
    return {"air_through.comp", k_air_through_comp, sizeof(k_air_through_comp)};
}

ShaderCode air_bounce_comp() {
    return {"air_bounce.comp", k_air_bounce_comp, sizeof(k_air_bounce_comp)};
}

ShaderCode air_view_comp() {
    return {"air_view.comp", k_air_view_comp, sizeof(k_air_view_comp)};
}

ShaderCode cloud_noise_comp() {
    return {"cloud_noise.comp", k_cloud_noise_comp, sizeof(k_cloud_noise_comp)};
}

ShaderCode clouds_comp() {
    return {"clouds.comp", k_clouds_comp, sizeof(k_clouds_comp)};
}

ShaderCode cloud_blend_comp() {
    return {"cloud_blend.comp", k_cloud_blend_comp, sizeof(k_cloud_blend_comp)};
}

ShaderCode cloud_shade_comp() {
    return {"cloud_shade.comp", k_cloud_shade_comp, sizeof(k_cloud_shade_comp)};
}

ShaderCode sky_paint_comp() {
    return {"sky_paint.comp", k_sky_paint_comp, sizeof(k_sky_paint_comp)};
}

ShaderCode exposure_comp() {
    return {"exposure.comp", k_exposure_comp, sizeof(k_exposure_comp)};
}

ShaderCode swarm_solid_vert() {
    return {"swarm_solid.vert", k_swarm_solid_vert, sizeof(k_swarm_solid_vert)};
}

ShaderCode swarm_glow_vert() {
    return {"swarm_glow.vert", k_swarm_glow_vert, sizeof(k_swarm_glow_vert)};
}

ShaderCode swarm_solid_frag() {
    return {"swarm_solid.frag", k_swarm_solid_frag, sizeof(k_swarm_solid_frag)};
}

ShaderCode swarm_solid_rich_frag() {
    return {"swarm_solid_rich.frag", k_swarm_solid_rich_frag, sizeof(k_swarm_solid_rich_frag)};
}

ShaderCode swarm_glow_frag() {
    return {"swarm_glow.frag", k_swarm_glow_frag, sizeof(k_swarm_glow_frag)};
}

ShaderCode deform_comp() {
    return {"deform.comp", k_deform_comp, sizeof(k_deform_comp)};
}
ShaderCode bloom_shrink_comp() {
    return {"bloom_shrink.comp", k_bloom_shrink_comp, sizeof(k_bloom_shrink_comp)};
}

ShaderCode bloom_grow_comp() {
    return {"bloom_grow.comp", k_bloom_grow_comp, sizeof(k_bloom_grow_comp)};
}

ShaderCode sky_blend_comp() {
    return {"sky_blend.comp", k_sky_blend_comp, sizeof(k_sky_blend_comp)};
}

ShaderCode sky_filter_comp() {
    return {"sky_filter.comp", k_sky_filter_comp, sizeof(k_sky_filter_comp)};
}
ShaderCode lens_blur_comp() {
    return {"lens_blur.comp", k_lens_blur_comp, sizeof(k_lens_blur_comp)};
}
ShaderCode lens_combine_comp() {
    return {"lens_combine.comp", k_lens_combine_comp, sizeof(k_lens_combine_comp)};
}
ShaderCode lens_motion_comp() {
    return {"lens_motion.comp", k_lens_motion_comp, sizeof(k_lens_motion_comp)};
}
ShaderCode lens_shrink_comp() {
    return {"lens_shrink.comp", k_lens_shrink_comp, sizeof(k_lens_shrink_comp)};
}
ShaderCode lens_tiles_comp() {
    return {"lens_tiles.comp", k_lens_tiles_comp, sizeof(k_lens_tiles_comp)};
}
ShaderCode mirror_vert() {
    return {"mirror.vert", k_mirror_vert, sizeof(k_mirror_vert)};
}
ShaderCode mirror_frag() {
    return {"mirror.frag", k_mirror_frag, sizeof(k_mirror_frag)};
}
ShaderCode mirror_finish_comp() {
    return {"mirror_finish.comp", k_mirror_finish_comp, sizeof(k_mirror_finish_comp)};
}
ShaderCode shadow_tiles_comp() {
    return {"shadow_tiles.comp", k_shadow_tiles_comp, sizeof(k_shadow_tiles_comp)};
}
ShaderCode shadow_tiles_agree_comp() {
    return {"shadow_tiles_agree.comp", k_shadow_tiles_agree_comp,
            sizeof(k_shadow_tiles_agree_comp)};
}
ShaderCode shadow_tiles_water_comp() {
    return {"shadow_tiles_water.comp", k_shadow_tiles_water_comp,
            sizeof(k_shadow_tiles_water_comp)};
}

ShaderCode shadow_edges_water_comp() {
    return {"shadow_edges_water.comp", k_shadow_edges_water_comp,
            sizeof(k_shadow_edges_water_comp)};
}

ShaderCode shadow_edges_comp() {
    return {"shadow_edges.comp", k_shadow_edges_comp, sizeof(k_shadow_edges_comp)};
}
ShaderCode shafts_comp() {
    return {"shafts.comp", k_shafts_comp, sizeof(k_shafts_comp)};
}
ShaderCode ui_vert() {
    return {"ui.vert", k_ui_vert, sizeof(k_ui_vert)};
}
ShaderCode ui_frag() {
    return {"ui.frag", k_ui_frag, sizeof(k_ui_frag)};
}

}  // namespace kiln::shaders
