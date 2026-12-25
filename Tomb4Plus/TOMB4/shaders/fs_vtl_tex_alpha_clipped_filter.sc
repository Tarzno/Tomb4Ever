$input v_color0, v_color1, v_texcoord0, v_texcoord1

#include "common.sh"
#include "fog.sh"

SAMPLER2D(s_texColor,  0);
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
	
	// tomb4.exe's standing alpha state for these draws (drawtypes 0, 1 and 4)
	// is ALPHAFUNC = NOTEQUAL with ALPHAREF = 0 (set once at 0x474f88), plus
	// SRCBLEND/DESTBLEND = SRCALPHA/INVSRCALPHA. So the test only rejects
	// FULLY transparent texels and every partial alpha is BLENDED - it is not
	// a cutout. This used to snap the alpha to a hard edge at 0.5 with an
	// fwidth() ramp, which turned any authored alpha gradient into a
	// one-pixel step: the horizon fade band of a sky mesh is a 0 -> 255 alpha
	// step just a few texels tall, stretched across the whole screen, and it
	// is the bilinear filtering of THAT which is supposed to become the soft
	// sky-to-ground transition. Matches fs_vtl_tex_alpha_clipped_point.sc,
	// which was already doing it this way.
	if (outCol.a <= 0.00) {
		discard;
	}

	// Blend fog
	float fogFactor = CalculateDistanceFogFactor(gl_FragCoord, u_fogParameters);
	outCol.rgb = mix(outCol.rgb, u_fogColor.rgb, fogFactor);

	// Volumetric Fog
	outCol.rgb = mix(outCol.rgb, u_volumetricFogColor.rgb, 1.0 - vCol1.a) + vCol1.rgb;

	gl_FragColor = outCol;
}