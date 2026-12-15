

#ifdef _WIN32
extern "C" _declspec(dllexport) unsigned int NvOptimusEnablement = 0x00000001;
#endif

#include <GL/glew.h>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <chrono>
#include <iostream>

#include <labhelper.h>
#include <imgui.h>
#include <imgui_impl_sdl_gl3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/transform.hpp>
#include <stb_image.h>
using namespace glm;

#include <Model.h>
#include "hdr.h"
#include "fbo.h"

#include "heightfield.h"


using std::min;
using std::max;

///////////////////////////////////////////////////////////////////////////////
// Various globals
///////////////////////////////////////////////////////////////////////////////
SDL_Window* g_window = nullptr;
float currentTime = 0.0f;
float previousTime = 0.0f;
float deltaTime = 0.0f;
bool showUI = true;
int windowWidth, windowHeight;

// Mouse input
ivec2 g_prevMouseCoords = { -1, -1 };
bool g_isMouseDragging = false;
bool g_isMouseRightDragging = false;

///////////////////////////////////////////////////////////////////////////////
// Shader programs
///////////////////////////////////////////////////////////////////////////////
GLuint shaderProgram;       // Shader for rendering the final image
GLuint simpleShaderProgram;
GLuint backgroundProgram;

GLuint heightfieldProgram; 
GLuint heightfieldShadowProgram;
HeightField terrain; 
FboInfo shadowMapFB;
int shadowMapResolution = 4048;

///////////////////////////////////////////////////////////////////////////////
// Environment
///////////////////////////////////////////////////////////////////////////////
float environment_multiplier = 1.5f;
GLuint environmentMap, irradianceMap, reflectionMap;
const std::string envmap_base_name = "001";
vec3 sunDirection;
vec3 sunRadiance;
vec3 lightMarkerPosition;
vec3 point_light_color = vec3(1.0f);
float point_light_intensity_multiplier = 1200.0f;


///////////////////////////////////////////////////////////////////////////////
// Camera parameters.
///////////////////////////////////////////////////////////////////////////////
vec3 cameraPosition(-70.0f, 50.0f, 70.0f);
vec3 cameraDirection = normalize(vec3(0.0f) - cameraPosition);
float cameraSpeed = 10.f;

vec3 worldUp(0.0f, 1.0f, 0.0f);

///////////////////////////////////////////////////////////////////////////////
// Models
///////////////////////////////////////////////////////////////////////////////
labhelper::Model* fighterModel = nullptr;
labhelper::Model* landingpadModel = nullptr;

mat4 roomModelMatrix;
mat4 landingPadModelMatrix;
mat4 fighterModelMatrix;

float shipSpeed = 50;

///////////////////////////////////////////////////////////////////////////////
// Light source
///////////////////////////////////////////////////////////////////////////////
vec3 lightPosition;
float lightAzimuth = 0.f;
float lightZenith = 45.f;
float lightDistance = 55.f;
bool animateLight = true;
//vec3 point_light_color = vec3(1.f, 1.f, 1.f);
bool useSpotLight = false;
float innerSpotlightAngle = 17.5f;
float outerSpotlightAngle = 22.5f;
//float point_light_intensity_multiplier = 10000.0f;

///////////////////////////////////////////////////////////////////////////////
// Shadow map
///////////////////////////////////////////////////////////////////////////////
enum ClampMode
{
	Edge = 1,
	Border = 2
};

//FboInfo shadowMapFB;
//int shadowMapResolution = 128;
int shadowMapClampMode = ClampMode::Edge;
bool shadowMapClampBorderShadowed = false;
bool usePolygonOffset = false;
bool useSoftFalloff = false;
bool useHardwarePCF = false;
float polygonOffset_factor = 6.0f;
float polygonOffset_units = 15000.0f;

float terrainHeightScale = 0.2f;
vec3 terrainMaterialColor(1.0f);
float terrainMetalness = 0.0f;
float terrainFresnel = 0.04f;
float terrainShininess = 32.0f;

void configureShadowMapTexture()
{
	glBindTexture(GL_TEXTURE_2D, shadowMapFB.depthBuffer);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
	                shadowMapClampMode == ClampMode::Edge ? GL_CLAMP_TO_EDGE : GL_CLAMP_TO_BORDER);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
	                shadowMapClampMode == ClampMode::Edge ? GL_CLAMP_TO_EDGE : GL_CLAMP_TO_BORDER);
	const float borderDepth = shadowMapClampBorderShadowed ? 0.0f : 1.0f;
	const float shadowBorder[] = { borderDepth, borderDepth, borderDepth, borderDepth };
	glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, shadowBorder);
	const GLint filter = useHardwarePCF ? GL_LINEAR : GL_NEAREST;
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
}

void replaceShaderProgram(GLuint& program, GLuint replacement)
{
	if(replacement == 0)
		return;
	if(program != 0)
		glDeleteProgram(program);
	program = replacement;
}

void findSunInEnvironment(const std::string& path, vec3& direction, vec3& radiance)
{
	int width, height, components;
	stbi_set_flip_vertically_on_load(true);
	float* image = stbi_loadf(path.c_str(), &width, &height, &components, 3);
	if(image == nullptr)
	{
		std::cerr << "Failed to load environment map for sun direction: " << path << '\n';
		std::exit(EXIT_FAILURE);
	}

	int sunX = 0;
	int sunY = 0;
	float brightest = -1.0f;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int index = 3 * (y * width + x);
			const float luminance = 0.2126f * image[index] + 0.7152f * image[index + 1]
			                        + 0.0722f * image[index + 2];
			if(luminance > brightest)
			{
				brightest = luminance;
				sunX = x;
				sunY = y;
			}
		}
	}

	const float u = (sunX + 0.5f) / width;
	const float v = (sunY + 0.5f) / height;
	const float phi = 2.0f * 3.14159265359f * u;
	const float theta = 3.14159265359f * (1.0f - v);
	direction = normalize(vec3(sin(theta) * cos(phi), cos(theta), sin(theta) * sin(phi)));

	const int sunIndex = 3 * (sunY * width + sunX);
	radiance = vec3(image[sunIndex], image[sunIndex + 1], image[sunIndex + 2]) * 0.02f;
	stbi_image_free(image);
}


void loadShaders(bool is_reload)
{
	replaceShaderProgram(simpleShaderProgram,
	                     labhelper::loadShaderProgram("../project/simple.vert", "../project/simple.frag",
	                                                  is_reload));
	replaceShaderProgram(backgroundProgram,
	                     labhelper::loadShaderProgram("../project/fullscreenQuad.vert",
	                                                  "../project/background.frag", is_reload));
	replaceShaderProgram(shaderProgram,
	                     labhelper::loadShaderProgram("../project/shading.vert",
	                                                  "../project/shading.frag", is_reload));
	replaceShaderProgram(heightfieldProgram,
	                     labhelper::loadShaderProgram("../project/heightfield.vert",
	                                                  "../project/shading.frag", is_reload));
	replaceShaderProgram(heightfieldShadowProgram,
	                     labhelper::loadShaderProgram("../project/heightfield.vert",
	                                                  "../project/simple.frag", is_reload));
}



///////////////////////////////////////////////////////////////////////////////
/// This function is called once at the start of the program and never again
///////////////////////////////////////////////////////////////////////////////
void initialize()
{
	ENSURE_INITIALIZE_ONLY_ONCE();

	///////////////////////////////////////////////////////////////////////
	//		Load Shaders
	///////////////////////////////////////////////////////////////////////
	loadShaders(false);

	///////////////////////////////////////////////////////////////////////
	// Load models and set up model matrices
	///////////////////////////////////////////////////////////////////////
	fighterModel = labhelper::loadModelFromOBJ("../scenes/space-ship.obj");
	landingpadModel = labhelper::loadModelFromOBJ("../scenes/landingpad.obj");

	roomModelMatrix = mat4(1.0f);
	fighterModelMatrix = translate(15.0f * worldUp);
	landingPadModelMatrix = mat4(1.0f);

	///////////////////////////////////////////////////////////////////////
	// Load environment map
	///////////////////////////////////////////////////////////////////////
	const int roughnesses = 8;
	std::vector<std::string> filenames;
	for(int i = 0; i < roughnesses; i++)
		filenames.push_back("../scenes/envmaps/" + envmap_base_name + "_dl_" + std::to_string(i) + ".hdr");

	environmentMap = labhelper::loadHdrTexture("../scenes/envmaps/" + envmap_base_name + ".hdr");
	irradianceMap = labhelper::loadHdrTexture("../scenes/envmaps/" + envmap_base_name + "_irradiance.hdr");
	reflectionMap = labhelper::loadHdrMipmapTexture(filenames);
	findSunInEnvironment("../scenes/envmaps/" + envmap_base_name + ".hdr", sunDirection, sunRadiance);
	shadowMapFB.resize(shadowMapResolution, shadowMapResolution);
	configureShadowMapTexture();

    terrain.generateMesh(1024);
	terrain.loadHeightField("../scenes/nlsFinland/L3123F.png");
    terrain.loadDiffuseTexture("../scenes/nlsFinland/L3123F_downscaled.jpg");

	glEnable(GL_DEPTH_TEST); // enable Z-buffering
	glEnable(GL_CULL_FACE);  // enables backface culling



}

void debugDrawLight(const glm::mat4& viewMatrix,
                    const glm::mat4& projectionMatrix,
                    const glm::vec3& worldSpaceLightPos)
{
	mat4 modelMatrix = glm::translate(worldSpaceLightPos);
	glUseProgram(simpleShaderProgram);
	labhelper::setUniformSlow(simpleShaderProgram, "modelViewProjectionMatrix",
	                          projectionMatrix * viewMatrix * modelMatrix);
	labhelper::setUniformSlow(simpleShaderProgram, "material_color", vec3(1, 1, 1));
	labhelper::debugDrawSphere();
}

void drawBackground(const mat4& viewMatrix, const mat4& projectionMatrix)
{
	glUseProgram(backgroundProgram);
	labhelper::setUniformSlow(backgroundProgram, "environment_multiplier", environment_multiplier);
	labhelper::setUniformSlow(backgroundProgram, "inv_PV", inverse(projectionMatrix * viewMatrix));
	labhelper::setUniformSlow(backgroundProgram, "camera_pos", cameraPosition);
	labhelper::drawFullScreenQuad();
}

void drawMovingLightMarker(const mat4& viewMatrix, const mat4& projectionMatrix)
{
	glUseProgram(simpleShaderProgram);
	labhelper::setUniformSlow(simpleShaderProgram, "modelViewProjectionMatrix",
	                          projectionMatrix * viewMatrix * translate(lightMarkerPosition));
	labhelper::setUniformSlow(simpleShaderProgram, "material_color", vec3(1.0f));
	labhelper::debugDrawSphere();
}


///////////////////////////////////////////////////////////////////////////////
/// This function is used to draw the main objects on the scene
///////////////////////////////////////////////////////////////////////////////
void drawScene(GLuint currentShaderProgram,
               const mat4& viewMatrix,
               const mat4& projectionMatrix,
               const mat4& lightMatrix)
{
	glUseProgram(currentShaderProgram);
	vec4 viewSpaceLightPosition = viewMatrix * vec4(lightMarkerPosition, 1.0f);
	labhelper::setUniformSlow(currentShaderProgram, "point_light_color", point_light_color);
	labhelper::setUniformSlow(currentShaderProgram, "point_light_intensity_multiplier",
	                          point_light_intensity_multiplier);
	labhelper::setUniformSlow(currentShaderProgram, "viewSpaceLightPosition",
	                          vec3(viewSpaceLightPosition));
	labhelper::setUniformSlow(currentShaderProgram, "viewSpaceLightDir",
	                          normalize(vec3(viewMatrix * vec4(-lightMarkerPosition, 0.0f))));
	labhelper::setUniformSlow(currentShaderProgram, "useSpotLight", useSpotLight ? 1 : 0);
	labhelper::setUniformSlow(currentShaderProgram, "useSoftFalloff", useSoftFalloff ? 1 : 0);
	labhelper::setUniformSlow(currentShaderProgram, "spotInnerAngle",
	                          cos(radians(innerSpotlightAngle)));
	labhelper::setUniformSlow(currentShaderProgram, "spotOuterAngle",
	                          cos(radians(outerSpotlightAngle)));
	// Environment
	labhelper::setUniformSlow(currentShaderProgram, "environment_multiplier", environment_multiplier);
	labhelper::setUniformSlow(currentShaderProgram, "viewInverse", inverse(viewMatrix));
	labhelper::setUniformSlow(currentShaderProgram, "viewSpaceSunDirection",
	                          normalize(vec3(viewMatrix * vec4(sunDirection, 0.0f))));
	labhelper::setUniformSlow(currentShaderProgram, "sunRadiance", sunRadiance);
	labhelper::setUniformSlow(currentShaderProgram, "lightMatrix",
	                          translate(vec3(0.5f)) * scale(vec3(0.5f)) * lightMatrix
	                              * inverse(viewMatrix));

	// landing pad
	labhelper::setUniformSlow(currentShaderProgram, "modelViewProjectionMatrix",
	                          projectionMatrix * viewMatrix * landingPadModelMatrix);
	labhelper::setUniformSlow(currentShaderProgram, "modelViewMatrix", viewMatrix * landingPadModelMatrix);
	labhelper::setUniformSlow(currentShaderProgram, "normalMatrix",
	                          inverse(transpose(viewMatrix * landingPadModelMatrix)));

	labhelper::render(landingpadModel);

	// Fighter
	labhelper::setUniformSlow(currentShaderProgram, "modelViewProjectionMatrix",
	                          projectionMatrix * viewMatrix * fighterModelMatrix);
	labhelper::setUniformSlow(currentShaderProgram, "modelViewMatrix", viewMatrix * fighterModelMatrix);
	labhelper::setUniformSlow(currentShaderProgram, "normalMatrix",
	                          inverse(transpose(viewMatrix * fighterModelMatrix)));

	labhelper::render(fighterModel);
}

void drawShadowCasters(const mat4& lightViewProjectionMatrix, const mat4& terrainModelMatrix)
{
	glActiveTexture(GL_TEXTURE10);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0);
	glBindFramebuffer(GL_FRAMEBUFFER, shadowMapFB.framebufferId);
	glViewport(0, 0, shadowMapFB.width, shadowMapFB.height);
	glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
	glClearDepth(1.0);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	if(usePolygonOffset)
	{
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(polygonOffset_factor, polygonOffset_units);
	}

	glUseProgram(simpleShaderProgram);
	labhelper::setUniformSlow(simpleShaderProgram, "modelViewProjectionMatrix",
	                          lightViewProjectionMatrix * landingPadModelMatrix);
	labhelper::render(landingpadModel);
	labhelper::setUniformSlow(simpleShaderProgram, "modelViewProjectionMatrix",
	                          lightViewProjectionMatrix * fighterModelMatrix);
	labhelper::render(fighterModel);

	glUseProgram(heightfieldShadowProgram);
	labhelper::setUniformSlow(heightfieldShadowProgram, "modelViewProjectionMatrix",
	                          lightViewProjectionMatrix * terrainModelMatrix);
	labhelper::setUniformSlow(heightfieldShadowProgram, "heightScale", terrainHeightScale);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, terrain.m_texid_hf);
	labhelper::setUniformSlow(heightfieldShadowProgram, "heightMap", 1);
	glActiveTexture(GL_TEXTURE0);
	terrain.submitTriangles();

	if(usePolygonOffset)
		glDisable(GL_POLYGON_OFFSET_FILL);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}


///////////////////////////////////////////////////////////////////////////////
/// This function will be called once per frame, so the code to set up
/// the scene for rendering should go here
///////////////////////////////////////////////////////////////////////////////
void display(void)
{
	///////////////////////////////////////////////////////////////////////////
	// Check if window size has changed and resize buffers as needed
	///////////////////////////////////////////////////////////////////////////
	{
		int w, h;
		SDL_GetWindowSize(g_window, &w, &h);
		if(w != windowWidth || h != windowHeight)
		{
			windowWidth = w;
			windowHeight = h;
		}
	}


	///////////////////////////////////////////////////////////////////////////
	// setup matrices
	///////////////////////////////////////////////////////////////////////////
	mat4 projMatrix = perspective(radians(45.0f), float(windowWidth) / float(windowHeight), 5.0f, 2000.0f);
	mat4 viewMatrix = lookAt(cameraPosition, cameraPosition + cameraDirection, worldUp);

	mat4 modelMatrix = translate(vec3(0.f, -10.f, 0.f)) * scale(vec3(300.f));
	if(shadowMapFB.width != shadowMapResolution || shadowMapFB.height != shadowMapResolution)
		shadowMapFB.resize(shadowMapResolution, shadowMapResolution);
	configureShadowMapTexture();
	const mat4 lightRotation = rotate(radians(lightAzimuth), worldUp)
	                           * rotate(radians(lightZenith), vec3(0.0f, 0.0f, 1.0f));
	lightPosition = vec3(lightRotation * vec4(lightDistance, 0.0f, 0.0f, 1.0f));
	lightMarkerPosition = lightPosition;
	mat4 lightViewMatrix = lookAt(lightMarkerPosition, vec3(0.0f),
	                              abs(dot(normalize(lightMarkerPosition), worldUp)) > 0.99f
	                                  ? vec3(0.0f, 0.0f, 1.0f)
	                                  : worldUp);
	mat4 lightProjectionMatrix = perspective(radians(90.0f), 1.0f, 5.0f, 1000.0f);
	mat4 lightViewProjectionMatrix = lightProjectionMatrix * lightViewMatrix;

	///////////////////////////////////////////////////////////////////////////
	// Bind the environment map(s) to unused texture units
	///////////////////////////////////////////////////////////////////////////
	glActiveTexture(GL_TEXTURE6);
	glBindTexture(GL_TEXTURE_2D, environmentMap);
	glActiveTexture(GL_TEXTURE7);
	glBindTexture(GL_TEXTURE_2D, irradianceMap);
	glActiveTexture(GL_TEXTURE8);
	glBindTexture(GL_TEXTURE_2D, reflectionMap);
	glActiveTexture(GL_TEXTURE0);

	drawShadowCasters(lightViewProjectionMatrix, modelMatrix);
	glActiveTexture(GL_TEXTURE10);
	glBindTexture(GL_TEXTURE_2D, shadowMapFB.depthBuffer);
	glActiveTexture(GL_TEXTURE0);


	///////////////////////////////////////////////////////////////////////////
	// Draw from camera
	///////////////////////////////////////////////////////////////////////////
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, windowWidth, windowHeight);
	glClearColor(0.2f, 0.2f, 0.8f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	drawBackground(viewMatrix, projMatrix);
	drawScene(shaderProgram, viewMatrix, projMatrix, lightViewProjectionMatrix);

	// hight field
	glUseProgram(heightfieldProgram);
	labhelper::setUniformSlow(heightfieldProgram, "modelViewProjectionMatrix",
	                          projMatrix * viewMatrix * modelMatrix);
	labhelper::setUniformSlow(heightfieldProgram, "modelViewMatrix", viewMatrix * modelMatrix);
	labhelper::setUniformSlow(heightfieldProgram, "normalMatrix",
	                          inverse(transpose(viewMatrix * modelMatrix)));
	labhelper::setUniformSlow(heightfieldProgram, "viewInverse", inverse(viewMatrix));
	labhelper::setUniformSlow(heightfieldProgram, "viewSpaceSunDirection",
	                          normalize(vec3(viewMatrix * vec4(sunDirection, 0.0f))));
	labhelper::setUniformSlow(heightfieldProgram, "sunRadiance", sunRadiance);
	vec4 viewSpaceMovingLightPosition = viewMatrix * vec4(lightMarkerPosition, 1.0f);
	labhelper::setUniformSlow(heightfieldProgram, "point_light_color", point_light_color);
	labhelper::setUniformSlow(heightfieldProgram, "point_light_intensity_multiplier",
	                          point_light_intensity_multiplier);
	labhelper::setUniformSlow(heightfieldProgram, "viewSpaceLightPosition",
	                          vec3(viewSpaceMovingLightPosition));
	labhelper::setUniformSlow(heightfieldProgram, "viewSpaceLightDir",
	                          normalize(vec3(viewMatrix * vec4(-lightMarkerPosition, 0.0f))));
	labhelper::setUniformSlow(heightfieldProgram, "useSpotLight", useSpotLight ? 1 : 0);
	labhelper::setUniformSlow(heightfieldProgram, "useSoftFalloff", useSoftFalloff ? 1 : 0);
	labhelper::setUniformSlow(heightfieldProgram, "spotInnerAngle",
	                          cos(radians(innerSpotlightAngle)));
	labhelper::setUniformSlow(heightfieldProgram, "spotOuterAngle",
	                          cos(radians(outerSpotlightAngle)));
	labhelper::setUniformSlow(heightfieldProgram, "lightMatrix",
	                          translate(vec3(0.5f)) * scale(vec3(0.5f)) * lightViewProjectionMatrix
	                              * inverse(viewMatrix));
	labhelper::setUniformSlow(heightfieldProgram, "shadowMapTex", 10);
	labhelper::setUniformSlow(heightfieldProgram, "environment_multiplier", environment_multiplier);
	labhelper::setUniformSlow(heightfieldProgram, "material_color", terrainMaterialColor);
	labhelper::setUniformSlow(heightfieldProgram, "material_metalness", terrainMetalness);
	labhelper::setUniformSlow(heightfieldProgram, "material_fresnel", terrainFresnel);
	labhelper::setUniformSlow(heightfieldProgram, "material_shininess", terrainShininess);
	labhelper::setUniformSlow(heightfieldProgram, "has_color_texture", 1);
	labhelper::setUniformSlow(heightfieldProgram, "has_emission_texture", 0);

	// Bind the height texture to unit 1 and tell the shader which unit to read
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, terrain.m_texid_hf); 
	labhelper::setUniformSlow(heightfieldProgram, "heightMap", 1);
	labhelper::setUniformSlow(heightfieldProgram, "heightScale", terrainHeightScale);

	glActiveTexture(GL_TEXTURE2);
	glBindTexture(GL_TEXTURE_2D, terrain.m_texid_diffuse);
	labhelper::setUniformSlow(heightfieldProgram, "diffuseTex", 2);
	
	glActiveTexture(GL_TEXTURE0);

	terrain.submitTriangles();
	drawMovingLightMarker(viewMatrix, projMatrix);


}


///////////////////////////////////////////////////////////////////////////////
/// This function is used to update the scene according to user input
///////////////////////////////////////////////////////////////////////////////
bool handleEvents(void)
{
	// Allow ImGui to capture events.
	ImGuiIO& io = ImGui::GetIO();

	// check events (keyboard among other)
	SDL_Event event;
	bool quitEvent = false;
	while(SDL_PollEvent(&event))
	{
		ImGui_ImplSdlGL3_ProcessEvent(&event);

		if(event.type == SDL_QUIT || (event.type == SDL_KEYUP && event.key.keysym.sym == SDLK_ESCAPE))
		{
			quitEvent = true;
		}
		else if(event.type == SDL_KEYUP && event.key.keysym.sym == SDLK_g)
		{
			showUI = !showUI;
		}
		else if(event.type == SDL_KEYUP && event.key.keysym.sym == SDLK_PRINTSCREEN)
		{
			labhelper::saveScreenshot();
		}
		if(event.type == SDL_MOUSEBUTTONDOWN
		   && (event.button.button == SDL_BUTTON_LEFT || event.button.button == SDL_BUTTON_RIGHT)
		   && (!showUI || !io.WantCaptureMouse))
		{
			if(event.button.button == SDL_BUTTON_LEFT)
				g_isMouseDragging = true;
			else
				g_isMouseRightDragging = true;
			int x;
			int y;
			SDL_GetMouseState(&x, &y);
			g_prevMouseCoords.x = x;
			g_prevMouseCoords.y = y;
		}

		if(!(SDL_GetMouseState(NULL, NULL) & SDL_BUTTON(SDL_BUTTON_LEFT)))
		{
			g_isMouseDragging = false;
		}
		if(!(SDL_GetMouseState(NULL, NULL) & SDL_BUTTON(SDL_BUTTON_RIGHT)))
			g_isMouseRightDragging = false;

		if(event.type == SDL_MOUSEMOTION && !io.WantCaptureMouse)
		{
			// More info at https://wiki.libsdl.org/SDL_MouseMotionEvent
			int delta_x = event.motion.x - g_prevMouseCoords.x;
			int delta_y = event.motion.y - g_prevMouseCoords.y;
			if(g_isMouseDragging)
			{
				float rotationSpeed = 0.4f;
				mat4 yaw = rotate(rotationSpeed * deltaTime * -delta_x, worldUp);
				mat4 pitch = rotate(rotationSpeed * deltaTime * -delta_y,
				                    normalize(cross(cameraDirection, worldUp)));
				cameraDirection = vec3(pitch * yaw * vec4(cameraDirection, 0.0f));
			}
			else if(g_isMouseRightDragging)
			{
				lightAzimuth = fmod(lightAzimuth + delta_x * 0.01f + 360.0f, 360.0f);
			}
			g_prevMouseCoords.x = event.motion.x;
			g_prevMouseCoords.y = event.motion.y;
		}
	}

	if(!io.WantCaptureKeyboard)
	{
		// check keyboard state (which keys are still pressed)
		const uint8_t* state = SDL_GetKeyboardState(nullptr);

		static bool was_shift_pressed = state[SDL_SCANCODE_LSHIFT];
		if(was_shift_pressed && !state[SDL_SCANCODE_LSHIFT])
			cameraSpeed /= 5;
		if(!was_shift_pressed && state[SDL_SCANCODE_LSHIFT])
			cameraSpeed *= 5;
		was_shift_pressed = state[SDL_SCANCODE_LSHIFT];

		vec3 cameraRight = cross(cameraDirection, worldUp);
		if(state[SDL_SCANCODE_W])
			cameraPosition += cameraSpeed * deltaTime * cameraDirection;
		if(state[SDL_SCANCODE_S])
			cameraPosition -= cameraSpeed * deltaTime * cameraDirection;
		if(state[SDL_SCANCODE_A])
			cameraPosition -= cameraSpeed * deltaTime * cameraRight;
		if(state[SDL_SCANCODE_D])
			cameraPosition += cameraSpeed * deltaTime * cameraRight;
		if(state[SDL_SCANCODE_Q])
			cameraPosition -= cameraSpeed * deltaTime * worldUp;
		if(state[SDL_SCANCODE_E])
			cameraPosition += cameraSpeed * deltaTime * worldUp;
	}

	if(animateLight)
		lightAzimuth = fmod(lightAzimuth + deltaTime * 90.0f, 360.0f);
	return quitEvent;
}


///////////////////////////////////////////////////////////////////////////////
/// This function is to hold the general GUI logic
///////////////////////////////////////////////////////////////////////////////

void gui()
{
	if(!ImGui::Begin("Debug"))
	{
		ImGui::End();
		return;
	}

	if(ImGui::CollapsingHeader("Lighting", "lighting", true, true))
	{
		ImGui::SliderFloat("Environment multiplier", &environment_multiplier, 0.0f, 10.0f);
		ImGui::SliderFloat("Point light intensity", &point_light_intensity_multiplier, 0.0f, 10000.0f);
		ImGui::Checkbox("Animate light", &animateLight);
		ImGui::SliderFloat("Light azimuth", &lightAzimuth, 0.0f, 360.0f);
		ImGui::SliderFloat("Light zenith", &lightZenith, 0.0f, 90.0f);
		ImGui::Checkbox("Use spot light", &useSpotLight);
		ImGui::Checkbox("Use soft falloff", &useSoftFalloff);
		ImGui::SliderFloat("Inner deg.", &innerSpotlightAngle, 0.0f, 90.0f);
		ImGui::SliderFloat("Outer deg.", &outerSpotlightAngle, 0.0f, 90.0f);
		if(innerSpotlightAngle > outerSpotlightAngle)
			outerSpotlightAngle = innerSpotlightAngle;
	}

	if(ImGui::CollapsingHeader("Shadow map", "shadow_map", true, true))
	{
		ImGui::SliderInt("Resolution", &shadowMapResolution, 32, 4096);
		ImGui::Checkbox("Use polygon offset", &usePolygonOffset);
		ImGui::SliderFloat("Factor", &polygonOffset_factor, 0.0f, 10.0f);
		ImGui::SliderFloat("Units", &polygonOffset_units, 0.0f, 100000.0f);
		ImGui::RadioButton("Clamp to edge", &shadowMapClampMode, ClampMode::Edge);
		ImGui::RadioButton("Clamp to border", &shadowMapClampMode, ClampMode::Border);
		ImGui::Checkbox("Border as shadow", &shadowMapClampBorderShadowed);
		ImGui::Checkbox("Use hardware PCF", &useHardwarePCF);
	}

	if(ImGui::CollapsingHeader("Terrain shading", "terrain_shading", true, true))
	{
		ImGui::SliderFloat("Height scale", &terrainHeightScale, 0.0f, 2.0f);
		ImGui::SliderFloat("Metalness", &terrainMetalness, 0.0f, 1.0f);
		ImGui::SliderFloat("Fresnel", &terrainFresnel, 0.0f, 1.0f);
		ImGui::SliderFloat("Shininess", &terrainShininess, 1.0f, 256.0f);
	}

	if(ImGui::Button("Reload Shaders"))
		loadShaders(true);
	ImGui::Text("Application average %.3f ms/frame (%.1f FPS)",
	            1000.0f / ImGui::GetIO().Framerate, ImGui::GetIO().Framerate);
	ImGui::End();
}


int main(int argc, char* argv[])
{
	g_window = labhelper::init_window_SDL("OpenGL Project");

	initialize();

	bool stopRendering = false;
	auto startTime = std::chrono::system_clock::now();

	while(!stopRendering)
	{
		//update currentTime
		std::chrono::duration<float> timeSinceStart = std::chrono::system_clock::now() - startTime;
		previousTime = currentTime;
		currentTime = timeSinceStart.count();
		deltaTime = currentTime - previousTime;

		// Inform imgui of new frame
		ImGui_ImplSdlGL3_NewFrame(g_window);

		// check events (keyboard among other)
		stopRendering = handleEvents();

		// render to window
		display();

		// Render overlay GUI.
		if(showUI)
		{
			gui();
		}

		// Render the GUI.
		ImGui::Render();

		// Swap front and back buffer. This frame will now been displayed.
		labhelper::swapWindow(g_window);
	}
	// Free Models
	labhelper::freeModel(fighterModel);
	labhelper::freeModel(landingpadModel);

	// Shut down everything. This includes the window and all other subsystems.
	labhelper::shutDown(g_window);
	return 0;
}
