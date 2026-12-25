#include "kiln/render/shaders.h"

#include "shaders/fullscreen.vert.h"
#include "shaders/gbuffer.frag.h"
#include "shaders/gbuffer.vert.h"
#include "shaders/gbuffer_cutout.frag.h"
#include "shaders/lighting.frag.h"
#include "shaders/occlusion.frag.h"
#include "shaders/occlusion_blur.frag.h"
#include "shaders/present.frag.h"
#include "shaders/shadow.vert.h"
#include "shaders/shadow_cutout.frag.h"
#include "shaders/shadow_cutout.vert.h"
#include "shaders/sky_filter.comp.h"
#include "shaders/sky_project.comp.h"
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
