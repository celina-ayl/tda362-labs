#version 420

// required by GLSL spec Sect 4.5.3 (though nvidia does not, amd does)
precision highp float;

///////////////////////////////////////////////////////////////////////////////
// Material
///////////////////////////////////////////////////////////////////////////////
uniform vec3 material_color = vec3(1, 1, 1);
uniform float material_metalness = 0;
uniform float material_fresnel = 0;
uniform float material_shininess = 0;
uniform vec3 material_emission = vec3(0);

uniform int has_color_texture = 0;
layout(binding = 0) uniform sampler2D diffuseTex;
uniform int has_emission_texture = 0;
layout(binding = 5) uniform sampler2D emissiveMap;

///////////////////////////////////////////////////////////////////////////////
// Environment
///////////////////////////////////////////////////////////////////////////////
layout(binding = 6) uniform sampler2D environmentMap;
layout(binding = 7) uniform sampler2D irradianceMap;
layout(binding = 8) uniform sampler2D reflectionMap;
uniform float environment_multiplier;

///////////////////////////////////////////////////////////////////////////////
// Constants
///////////////////////////////////////////////////////////////////////////////
#define PI 3.14159265359

///////////////////////////////////////////////////////////////////////////////
// Input varyings from vertex shader
///////////////////////////////////////////////////////////////////////////////
in vec2 texCoord;
in vec3 viewSpaceNormal;
in vec3 viewSpacePosition;
in vec4 shadowMapCoord;

///////////////////////////////////////////////////////////////////////////////
// Input uniform variables
///////////////////////////////////////////////////////////////////////////////
uniform mat4 viewInverse;
uniform vec3 viewSpaceSunDirection;
uniform vec3 sunRadiance;
uniform vec3 point_light_color = vec3(1.0);
uniform float point_light_intensity_multiplier = 5000.0;
uniform vec3 viewSpaceLightPosition;
uniform vec3 viewSpaceLightDir;
uniform int useSpotLight;
uniform int useSoftFalloff;
uniform float spotInnerAngle;
uniform float spotOuterAngle;
layout(binding = 10) uniform sampler2DShadow shadowMapTex;

///////////////////////////////////////////////////////////////////////////////
// Output color
///////////////////////////////////////////////////////////////////////////////
layout(location = 0) out vec4 fragmentColor;



vec3 calculateDirectIllumiunation(vec3 wo, vec3 n, vec3 base_color)
{
	vec3 wi = normalize(viewSpaceSunDirection);
	float nDotWi = dot(n, wi);
	if(nDotWi <= 0.0)
		return vec3(0.0);

	vec3 Li = environment_multiplier * sunRadiance;
	vec3 diffuse = base_color * (1.0 / PI) * nDotWi * Li;
	vec3 wh = normalize(wi + wo);
	float nDotWh = max(0.0001, dot(n, wh));
	float nDotWo = max(0.0001, dot(n, wo));
	float woDotWh = max(0.0001, dot(wo, wh));
	float whDotWi = max(0.0001, dot(wh, wi));
	float D = ((material_shininess + 2.0) / (2.0 * PI)) *
	          pow(nDotWh, material_shininess);
	float F = material_fresnel + (1.0 - material_fresnel) *
	          pow(1.0 - whDotWi, 5.0);
	float G = min(1.0, min(2.0 * nDotWh * nDotWo / woDotWh,
	                       2.0 * nDotWh * nDotWi / woDotWh));
	float brdf = F * D * G / (4.0 * nDotWo * nDotWi);

	vec3 dielectric = brdf * (nDotWi * Li) + (1.0 - F) * diffuse;
	vec3 metal = brdf * base_color * (nDotWi * Li);
	return material_metalness * metal + (1.0 - material_metalness) * dielectric;
}

vec3 calculateMovingPointIllumination(vec3 wo, vec3 n, vec3 base_color)
{
	vec3 toLight = viewSpaceLightPosition - viewSpacePosition;
	float distanceToLight = length(toLight);
	vec3 wi = normalize(toLight);
	float nDotWi = dot(n, wi);
	if(nDotWi <= 0.0)
		return vec3(0.0);

	float spotAttenuation = 1.0;
	if(useSpotLight == 1)
	{
		float cosAngle = dot(wi, -normalize(viewSpaceLightDir));
		spotAttenuation = useSoftFalloff == 1 ? smoothstep(spotOuterAngle, spotInnerAngle, cosAngle)
		                                      : step(spotOuterAngle, cosAngle);
	}

	vec3 Li = point_light_intensity_multiplier * point_light_color
	          / max(distanceToLight * distanceToLight, 1.0);
	Li *= spotAttenuation;
	vec3 diffuse = base_color * (1.0 / PI) * nDotWi * Li;
	vec3 wh = normalize(wi + wo);
	float nDotWh = max(0.0001, dot(n, wh));
	float nDotWo = max(0.0001, dot(n, wo));
	float woDotWh = max(0.0001, dot(wo, wh));
	float whDotWi = max(0.0001, dot(wh, wi));
	float D = ((material_shininess + 2.0) / (2.0 * PI)) *
	          pow(nDotWh, material_shininess);
	float F = material_fresnel + (1.0 - material_fresnel) *
	          pow(1.0 - whDotWi, 5.0);
	float G = min(1.0, min(2.0 * nDotWh * nDotWo / woDotWh,
	                       2.0 * nDotWh * nDotWi / woDotWh));
	float brdf = F * D * G / (4.0 * nDotWo * nDotWi);

	vec3 dielectric = brdf * (nDotWi * Li) + (1.0 - F) * diffuse;
	vec3 metal = brdf * base_color * (nDotWi * Li);

	vec4 shadowCoord = shadowMapCoord;
	shadowCoord.z -= 0.001 * shadowCoord.w;
	float visibility = textureProj(shadowMapTex, shadowCoord);
	return visibility * (material_metalness * metal + (1.0 - material_metalness) * dielectric);
}

vec3 calculateIndirectIllumination(vec3 wo, vec3 n, vec3 base_color) 

//computes the light a surface receives from the whole sky (the environment map)

{
	vec3 worldNormal = normalize(vec3(viewInverse * vec4(n, 0.0)));
	float theta = acos(clamp(worldNormal.y, -1.0, 1.0));
	float phi = atan(worldNormal.z, worldNormal.x);
	if(phi < 0.0)
		phi += 2.0 * PI;
	vec2 lookup = vec2(phi / (2.0 * PI), 1.0 - theta / PI);
	vec3 Li = environment_multiplier * texture(irradianceMap, lookup).rgb;
	vec3 diffuse = base_color * (1.0 / PI) * Li;

	vec3 wi = normalize(reflect(-wo, n));
	vec3 reflection = normalize(vec3(viewInverse * vec4(wi, 0.0)));
	theta = acos(clamp(reflection.y, -1.0, 1.0));
	phi = atan(reflection.z, reflection.x);
	if(phi < 0.0)
		phi += 2.0 * PI;
	lookup = vec2(phi / (2.0 * PI), 1.0 - theta / PI);

	float roughness = sqrt(sqrt(2.0 / material_shininess));
	Li = environment_multiplier * textureLod(reflectionMap, lookup, roughness * 7.0).rgb;
	vec3 wh = normalize(wi + wo);
	float whDotWi = max(0.0001, dot(wh, wi));
	float F = material_fresnel + (1.0 - material_fresnel) *
	          pow(1.0 - whDotWi, 5.0);
	vec3 dielectric = F * Li + (1.0 - F) * diffuse;
	vec3 metal = F * base_color * Li;
	return material_metalness * metal + (1.0 - material_metalness) * dielectric;
}

void main()
{
	float visibility = 1.0;
	float attenuation = 1.0;

	vec3 wo = -normalize(viewSpacePosition);
	vec3 n = normalize(viewSpaceNormal);

	vec3 base_color = material_color;
	if(has_color_texture == 1)
	{
		base_color = base_color * texture(diffuseTex, texCoord).rgb;
	}

	// Direct illumination
	vec3 direct_illumination_term = calculateDirectIllumiunation(wo, n, base_color);
	direct_illumination_term += calculateMovingPointIllumination(wo, n, base_color);

	// Indirect illumination
	vec3 indirect_illumination_term = calculateIndirectIllumination(wo, n, base_color);

	///////////////////////////////////////////////////////////////////////////
	// Add emissive term. If emissive texture exists, sample this term.
	///////////////////////////////////////////////////////////////////////////
	vec3 emission_term = material_emission * material_color;
	if(has_emission_texture == 1)
	{
		emission_term = texture(emissiveMap, texCoord).rgb;
	}

	vec3 shading = direct_illumination_term + indirect_illumination_term + emission_term;

	fragmentColor = vec4(shading, 1.0);
}
