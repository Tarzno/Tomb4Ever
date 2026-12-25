$input v_color0, v_color1, v_texcoord0, v_texcoord1

#include "common.sh"

SAMPLER2D(s_texColor,  0);

// The inventory/pause backdrop in tomb4's "original" background mode: the
// captured game scene converted to grey exactly as RGBM_Mono does it,
// c = (r + b) / 2 (green is ignored), then scaled by the vertex colour.
// Used only for the MonoScreen blit (NGDrawMonoSceneBackdrop); no fog, the
// captured scene already carries its own.
void main()
{
	vec4 texColor_var = texture2D(s_texColor, v_texcoord0).rgba;

	// Vertex colour is swizzled.
	vec4 vCol0 = vec4(v_color0.b, v_color0.g, v_color0.r, 1.0);

	float c = (texColor_var.r + texColor_var.b) * 0.5;
	gl_FragColor = vec4(vec3(c, c, c) * vCol0.rgb, 1.0);
}
