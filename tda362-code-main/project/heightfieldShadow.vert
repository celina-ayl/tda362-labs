#version 420

layout(location = 0) in vec3 position;
layout(location = 2) in vec2 texCoordIn;

uniform mat4 modelViewProjectionMatrix;
uniform sampler2D heightMap;
uniform float heightScale;

void main()
{
	float height = textureLod(heightMap, texCoordIn, 0.0).r * heightScale;
	vec3 displacedPosition = position + vec3(0.0, height, 0.0);
	gl_Position = modelViewProjectionMatrix * vec4(displacedPosition, 1.0);
}
