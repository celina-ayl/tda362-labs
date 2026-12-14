#version 420
///////////////////////////////////////////////////////////////////////////////
// Input vertex attributes
///////////////////////////////////////////////////////////////////////////////
layout(location = 0) in vec3 position;		// flat grid position (y = 0), attribute 0 in generate
layout(location = 2) in vec2 texCoordIn;	// uv, attribute 2 in generateMesh

///////////////////////////////////////////////////////////////////////////////
// Input uniform variables
///////////////////////////////////////////////////////////////////////////////

uniform mat4 normalMatrix;
uniform mat4 modelViewMatrix;
uniform mat4 modelViewProjectionMatrix; 	// projection * view * model, set in drawScene
uniform mat4 lightMatrix;

uniform sampler2D heightMap;	// the height texture (texture unit set from C++)
uniform float heightScale;		// how tall the terrain is, in world units

///////////////////////////////////////////////////////////////////////////////
// Output to fragment shader
///////////////////////////////////////////////////////////////////////////////


out vec2 texCoord;	// passed on to the fragment shader
out vec3 viewSpacePosition;
out vec3 viewSpaceNormal;
out vec4 shadowMapCoord;

void main()
{
	texCoord = texCoordIn;

	vec2 texel = 1.0 / vec2(textureSize(heightMap, 0));

	//read the height of the ground at this point and at its four neighbours: left, right, down and up.
	float h = textureLod(heightMap, texCoordIn, 0.0).r * heightScale;
	float hL = textureLod(heightMap, texCoordIn - vec2(texel.x, 0.0), 0.0).r * heightScale;
	float hR = textureLod(heightMap, texCoordIn + vec2(texel.x, 0.0), 0.0).r * heightScale;
	float hD = textureLod(heightMap, texCoordIn - vec2(0.0, texel.y), 0.0).r * heightScale;
	float hU = textureLod(heightMap, texCoordIn + vec2(0.0, texel.y), 0.0).r * heightScale;

	vec3 objectNormal = normalize(vec3(
		-(hR - hL) / (3.0 * texel.x),
		1.0,
		-(hU - hD) / (3.0 * texel.y)));
	vec3 displacedPosition = position + vec3(0.0, h, 0.0);

	viewSpaceNormal = (normalMatrix * vec4(objectNormal, 0.0)).xyz;
	viewSpacePosition = (modelViewMatrix * vec4(displacedPosition, 1.0)).xyz;
	shadowMapCoord = lightMatrix * vec4(viewSpacePosition, 1.0);

	// a special built-in output. The GPU needs it to know where to draw the triangle
	gl_Position = modelViewProjectionMatrix * vec4(displacedPosition, 1.0);
}


