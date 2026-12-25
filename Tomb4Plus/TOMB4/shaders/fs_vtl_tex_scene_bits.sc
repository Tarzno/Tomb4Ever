$input v_color0, v_color1, v_texcoord0, v_texcoord1

#include "common.sh"

SAMPLER2D(s_texColor,  0);
// 0 - 255 a channel: the eight bits that a 0 bit and a 1 bit of the scene become.
uniform vec4 u_sceneBitsOfZero;
uniform vec4 u_sceneBitsOfOne;

// The kept game scene behind the inventory with TRNG's BKGDF_ADD_COLOR_OR / _AND / _XOR
// and BKGDF_ADD_NEGATIVE_EFFECT (log 1216). Windows does them bit by bit (GDI raster
// operations with a brush of one colour), and whatever is combined, each bit of the result
// depends on the same bit of the picture alone: one value for a 0 and one for a 1. Floats
// count the bits out, as GLSL 1.20 has no integer operators. No fog (the scene holds its
// own); the vertex colour is BKGDF_ADD_DARKNESS.
void main()
{
	vec3 rest = floor(texture2D(s_texColor, v_texcoord0).rgb * 255.0 + 0.5);
	vec3 ofZero = u_sceneBitsOfZero.rgb;
	vec3 ofOne = u_sceneBitsOfOne.rgb;
	vec3 sum = vec3(0.0, 0.0, 0.0);
	float place = 1.0;

	for (int i = 0; i < 8; i++)
	{
		vec3 restHalf = floor(rest * 0.5);
		vec3 zeroHalf = floor(ofZero * 0.5);
		vec3 oneHalf = floor(ofOne * 0.5);
		sum += mix(ofZero - zeroHalf * 2.0, ofOne - oneHalf * 2.0, rest - restHalf * 2.0) * place;
		rest = restHalf;
		ofZero = zeroHalf;
		ofOne = oneHalf;
		place *= 2.0;
	}

	// Vertex colour is swizzled.
	gl_FragColor = vec4(sum / 255.0 * vec3(v_color0.b, v_color0.g, v_color0.r), 1.0);
}
