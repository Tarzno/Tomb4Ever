$input v_color0, v_color1, v_texcoord0, v_texcoord1

#include "common.sh"
#include "fog.sh"

// tomb4's bump mapping (DrawBucket 0x470E00, DrawBuckets 0x471030): a polygon
// whose texture page has a bump page is drawn twice. First the bump page alone
// (fog off, no blending, colour op SELECTARG1 = the texture; the vertex
// specular is still added, D3DRENDERSTATE_SPECULARENABLE stays on). Then the
// polygon as usual, blended with SRCBLEND = DESTCOLOR and DESTBLEND = SRCCOLOR:
//
//     out = src * dst + dst * src = 2 * usual colour * bump page
//
// A bump page is an emboss map around mid-grey, so a flat spot keeps its
// colour and relief gets a light and a dark edge. Fog is part of "src", so a
// fogged wall is fog colour times the emboss too - the original's doing.
// Everything above the last two statements is fs_vtl_tex.sc.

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
	vec3 bump = clamp(texture2D(s_texBump, v_texcoord0).rgb + vCol1.rgb, 0.0, 1.0);
	outCol.rgb = clamp(outCol.rgb, 0.0, 1.0) * bump * 2.0;

	gl_FragColor = outCol;
}
