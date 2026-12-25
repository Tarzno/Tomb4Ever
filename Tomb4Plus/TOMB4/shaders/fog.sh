float CalculateFogFactor(float depth, float fog_start, float fog_end)
{
	float fogStart = (fog_start) / 2.0;
	float fogEnd = (fog_end) / 2.0;

	float fogDistance = depth;
	float fogFactor = (fogEnd - fogDistance) / (fogEnd - fogStart);
	fogFactor = clamp(fogFactor, 0.0, 1.0);

	return 1.0 - fogFactor;
}
// The depth CalculateFogFactor compares against (it halves start/end).
// gl_FragCoord.z / gl_FragCoord.w is NOT world depth here: the vertex w is
// 1/rhw = z / mone (mone = 2048) and z runs 0..2 through the ortho, so that
// quotient is z_world * sz / 4096 - about 5 at 20 blocks, against a halved
// fog start of 6144, i.e. no distance fog at all (log 666). When
// fog_parameters.z carries mone, reconstruct the true view depth instead;
// 0 keeps the old quotient (T4P_DEBUG_FOG_DEPTH_LEGACY and
// T4P_DEBUG_VOLUMETRIC_FOG_LEGACY only).
float CalculateFogDepth(vec4 frag_coord, vec4 fog_parameters)
{
	if (fog_parameters.z > 0.0)
		return 0.5 * fog_parameters.z / frag_coord.w;
	return frag_coord.z / frag_coord.w;
}
// The distance fog's share of a fragment. fog_parameters: x start, y end,
// z the depth mode above, w 1 = no distance fog - Volumetric FX on, where
// the exe fades the scene to black through the vertex colour instead and no
// fog colour shows (log 903).
float CalculateDistanceFogFactor(vec4 frag_coord, vec4 fog_parameters)
{
	if (fog_parameters.w > 0.5)
		return 0.0;
	return CalculateFogFactor(CalculateFogDepth(frag_coord, fog_parameters), fog_parameters.x, fog_parameters.y);
}
