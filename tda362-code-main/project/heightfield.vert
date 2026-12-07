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

uniform sampler2D heightMap;	// the height texture (texture unit set from C++)
uniform float heightScale;		// how tall the terrain is, in world units

///////////////////////////////////////////////////////////////////////////////
// Output to fragment shader
///////////////////////////////////////////////////////////////////////////////


out vec2 texCoord;	// passed on to the fragment shader
out vec3 viewSpacePosition;
out vec3 viewSpaceNormal;

void main()
{
	
	// .r holds the height, because the texture has one channel (GL_R32F)
	float h = texture(heightMap, texCoordIn).r;

	// Lift the vertex. The model matrix scales y by 1, so heightScale is in world units.
	vec3 displaced = position + vec3(0.0, h * heightScale, 0.0);

	texCoord = texCoordIn;

	// the fragment shader needs it for the photo
	gl_Position = modelViewProjectionMatrix * vec4(displaced, 1.0);
	
}


