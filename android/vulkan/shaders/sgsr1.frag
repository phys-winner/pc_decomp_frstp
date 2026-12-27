#version 310 es
/* Present-time Snapdragon Game Super Resolution 1 of the native Vulkan device
 * (android/vulkan/lib/present.cpp).  sgsr1_core.glsl is Qualcomm's sgsr1_shader_mobile_edge_direction.frag
 * (BSD-3-Clause, pin and adaptation in tools/build_rdvk.py): edge-directed 12-tap upscaling with adaptive
 * sharpening, in one pass and in the values as stored (gamma encoded), like EASU.
 *
 * Fetches per pixel: one bilinear sample and one green gather, three more gathers on an edge (five in
 * all).  EASU always takes twelve gathers.  Output size in specialization constants 3 and 4, surface
 * rotation in 5, source rectangle in the push constants, as in fsr1_easu.frag. */
#extension GL_GOOGLE_include_directive : require
precision highp float;
precision highp int;

layout(constant_id = 3) const uint s_output_width = 1u;
layout(constant_id = 4) const uint s_output_height = 1u;
layout(constant_id = 5) const uint s_pre_transform = 1u;
layout(set = 0, binding = 0) uniform mediump sampler2D s_image;
layout(location = 0) out mediump vec4 o_color;
layout(push_constant) uniform present_info_t { ivec2 src_offset; uvec2 src_extent; };

/* Names of the original shader: uniforms and the interpolated coordinate become globals. */
highp vec4 ViewportInfo[1];   /* texel size, source size */
highp vec4 in_TEXCOORD0;
#define ps0 s_image
#define out_Target0 o_color
#define UseEdgeDirection
#define main sgsr1_main
#include "sgsr1_core.glsl"
#undef main

void main() {
  /* Invert the VkSurfaceTransformFlagBitsKHR rotation for the logical output pixel. */
  uvec2 pixel = uvec2(gl_FragCoord.xy);
  switch (s_pre_transform) {
    case 2u: pixel = uvec2(pixel.y, s_output_height - 1u - pixel.x); break;
    case 4u: pixel = uvec2(s_output_width - 1u, s_output_height - 1u) - pixel; break;
    case 8u: pixel = uvec2(s_output_width - 1u - pixel.y, pixel.x); break;
    default: break;
  }
  highp vec2 source = vec2(src_extent);
  ViewportInfo[0] = vec4(1.0 / source, source);
  in_TEXCOORD0 = vec4((vec2(pixel) + 0.5) / vec2(uvec2(s_output_width, s_output_height)), 0.0, 1.0);
  sgsr1_main();
}
