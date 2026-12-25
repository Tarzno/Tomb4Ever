$input v_color0, v_color1, v_texcoord0, v_texcoord1

#include "common.sh"
#include "fog.sh"

// tomb4's bump mapping as FLEP's "Enable DOT3 bump mapping" has it (log 1322;
// fs_vtl_tex_bump.sc is the stock form). The patch changes three operands of
// the two passes (0x470E89, 0x470F4C, 0x470F5B and the same in DrawBuckets):
//
//   pass 1: colour op DOTPRODUCT3 of the bump page and the vertex colour
//           (COLORARG2 = CURRENT, at stage 0 the diffuse colour), no fog, the
//           vertex specular added as before:  dst = 4 * sum((t - .5)(d - .5))
//   pass 2: the polygon as usual, SRCBLEND = SRCALPHA, DESTBLEND = SRCCOLOR:
//           out = src * a + dst * src
//
// `a` is the texture's alpha (stage 0's ALPHAOP is SELECTARG1, 0x474E77 and
// 0x470EBA): 1 on a solid texel, so the surface keeps its colour and gains
// where the relief's normal faces the "light", the vertex colour itself.

SAMPLER2D(s_texColor,  0);
SAMPLER2D(s_texBump,  1);
uniform vec4 u_fogColor;
uniform vec4 u_volumetricFogColor;
uniform vec4 u_fogParameters;

void main()
{
	vec4 texColor_var = texture2D(s_texColor, v_texcoord0).rgba;

	// Vertex colour is swizzled.
	vec4 vCol0 = vec4(v_color0.b, v_color0.g, v_color0.r, 1.0);
	vec4 vCol1 = vec4(v_color1.b, v_color1.g, v_color1.r, v_color1.a);

	vec4 outCol = texColor_var * vCol0;

	// Blend fog
	float fogFactor = CalculateDistanceFogFactor(gl_FragCoord, u_fogParameters);
	outCol.rgb = mix(outCol.rgb, u_fogColor.rgb, fogFactor);

	// Volumetric Fog
	outCol.rgb = mix(outCol.rgb, u_volumetricFogColor.rgb, 1.0 - vCol1.a) + vCol1.rgb;

	// The first pass, as it sits in the frame buffer, and the blend.
	float relief = clamp(4.0 * dot(texture2D(s_texBump, v_texcoord0).rgb - 0.5, vCol0.rgb - 0.5), 0.0, 1.0);
	vec3 first = clamp(vec3_splat(relief) + vCol1.rgb, 0.0, 1.0);
	outCol.rgb = clamp(outCol.rgb, 0.0, 1.0) * (vec3_splat(texColor_var.a) + first);

	gl_FragColor = outCol;
}
