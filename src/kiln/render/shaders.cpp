#include "kiln/render/shaders.h"

#include "shaders/bloom_grow.comp.h"
#include "shaders/bloom_shrink.comp.h"
#include "shaders/deform.comp.h"
#include "shaders/fullscreen.vert.h"
#include "shaders/gbuffer.frag.h"
#include "shaders/gbuffer.vert.h"
#include "shaders/gbuffer_cutout.frag.h"
#include "shaders/lighting.frag.h"
#include "shaders/lighting_area.frag.h"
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
#include "shaders/probe_relight.comp.h"
#include "shaders/reflection_filter.comp.h"
#include "shaders/reflection_trace.comp.h"
#include "shaders/shadow.vert.h"
#include "shaders/shadow_cutout.frag.h"
#include "shaders/shadow_cutout.vert.h"
#include "shaders/sky_filter.comp.h"
#include "shaders/sky_project.comp.h"
#include "shaders/temporal.comp.h"
#include "shaders/tonemap.frag.h"
#include "shaders/transparent.frag.h"
#include "shaders/transparent_resolve.frag.h"
#include "shaders/ui.frag.h"
#include "shaders/ui.vert.h"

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
ShaderCode deform_comp() {
    return {"deform.comp", k_deform_comp, sizeof(k_deform_comp)};
}
ShaderCode bloom_shrink_comp() {
    return {"bloom_shrink.comp", k_bloom_shrink_comp, sizeof(k_bloom_shrink_comp)};
}

ShaderCode bloom_grow_comp() {
    return {"bloom_grow.comp", k_bloom_grow_comp, sizeof(k_bloom_grow_comp)};
}

ShaderCode sky_filter_comp() {
    return {"sky_filter.comp", k_sky_filter_comp, sizeof(k_sky_filter_comp)};
}
ShaderCode ui_vert() {
    return {"ui.vert", k_ui_vert, sizeof(k_ui_vert)};
}
ShaderCode ui_frag() {
    return {"ui.frag", k_ui_frag, sizeof(k_ui_frag)};
}

}  // namespace kiln::shaders
