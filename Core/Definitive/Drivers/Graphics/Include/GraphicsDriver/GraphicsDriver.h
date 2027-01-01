/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

////////////////////////////////////////////////////////////////////////////////
//
//  GraphicsDriver.h
//  Public factory, capability, and lifecycle entry points for modular graphics drivers
//  GeneralsX @refactor Mr. Meeseeks 08/12/2026 Decouple game code from concrete graphics drivers
//
////////////////////////////////////////////////////////////////////////////////

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

struct IDirect3D8;

namespace Definitive
{
namespace Graphics
{

/**
 * Target operating system bitmask used by drivers to declare supported platforms at compile time.
 */
enum class GraphicsPlatform : uint32_t
{
	None       = 0u,
	Windows    = 1u << 0,
	Linux      = 1u << 1,
	MacOS      = 1u << 2,
	Emscripten = 1u << 3,
	Other      = 1u << 4,
	All        = Windows | Linux | MacOS | Emscripten | Other
};

constexpr GraphicsPlatform operator|(GraphicsPlatform lhs, GraphicsPlatform rhs)
{
	return static_cast<GraphicsPlatform>(static_cast<uint32_t>(lhs) | static_cast<uint32_t>(rhs));
}

constexpr GraphicsPlatform operator&(GraphicsPlatform lhs, GraphicsPlatform rhs)
{
	return static_cast<GraphicsPlatform>(static_cast<uint32_t>(lhs) & static_cast<uint32_t>(rhs));
}

constexpr bool hasGraphicsPlatform(GraphicsPlatform mask, GraphicsPlatform target)
{
	return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(target)) != 0u;
}

constexpr GraphicsPlatform getCurrentGraphicsPlatform()
{
#if defined(_WIN32)
	return GraphicsPlatform::Windows;
#elif defined(__EMSCRIPTEN__)
	return GraphicsPlatform::Emscripten;
#elif defined(__APPLE__)
	return GraphicsPlatform::MacOS;
#elif defined(__linux__)
	return GraphicsPlatform::Linux;
#else
	return GraphicsPlatform::Other;
#endif
}

/**
 * Backend capability and windowing behavior flags consumed by DX8Wrapper and entry points.
 */
struct GraphicsDriverCaps
{
	bool supportsNativeMSAA;
	bool preferImmediatePresent;
	bool needsHighPixelDensity;
	bool allowsWindowResize;
	bool supportsWindowPositioning;
	bool supportsSplashScreen;
	bool needsVulkanLoader;
};

/**
 * Static contract describing a compiled graphics driver module, its OS compatibility, and lifecycle hooks.
 */
struct GraphicsDriverDescriptor
{
	const char *id;                               // Canonical lowercase identifier (e.g. "dxvk", "d3d8to9", "d3d8", "webgpu", "null")
	const char *alias;                            // Optional compatibility alias (e.g. "d3d9", "direct3d8", "none"), or nullptr
	const char *displayName;                      // Human-readable UI label
	const char *requirement;                      // Minimum hardware/runtime requirement description
	GraphicsPlatform supportedPlatforms;          // Target OS compatibility bitmask
	int defaultPriority;                          // Higher wins during "auto" selection (Null = 0)
	bool selectableInUI;                          // False for headless-only drivers (Null)
	GraphicsDriverCaps caps;                      // Backend capability and windowing behavior flags
	uint32_t (*getSDLWindowFlags)();              // SDL_WINDOW_* flags (returns 0 when SDL3 unavailable/headless)
	bool (*probe)(char *reasonBuffer, size_t reasonBufferSize); // Optional runtime probe (nullptr = always available)
	bool (*preInit)();                            // Optional idempotent pre-init hook before window/device creation
	::IDirect3D8 *(*createDirect3D8)(uint32_t sdkVersion);
	void (*shutdown)();                           // Optional teardown hook (called after IDirect3D8::Release())
	bool (*canSubmitFrame)();                     // Optional per-frame submit gate (nullptr = always true)
	const char *(*getLastError)();                // Optional diagnostic message from last failure (nullptr = none)
};

/**
 * Return all compiled driver descriptors sorted by defaultPriority descending.
 */
const std::vector<const GraphicsDriverDescriptor *> &getRegisteredGraphicsDrivers();

/**
 * Record the -graphicsDriver CLI argument before preInitGraphicsDriver().
 */
void setCommandLineGraphicsDriver(const char *driverId);

/**
 * Record the GraphicsDriver value loaded from OptionPreferences (Options.ini).
 */
void setConfiguredGraphicsDriver(const char *driverId);

/**
 * Record the active SDL_Window* (opaque void*) so graphics drivers like OpenGL can create contexts.
 */
void setSDLWindow(void *sdlWindow);

/**
 * Retrieve the recorded active SDL_Window* (or nullptr if unset).
 */
void *getSDLWindow();

/**
 * Resolve the effective graphics driver descriptor according to selection precedence:
 *   preferredDriver -> CLI (-graphicsDriver) -> DEFINITIVE_GRAPHICS_DRIVER -> configured Options.ini -> priority.
 */
const GraphicsDriverDescriptor *resolveGraphicsDriver(const char *preferredDriver = nullptr);

/**
 * Perform driver-specific pre-initialization before creating the SDL3 window or Direct3D 8 device.
 * Idempotent for the resolved driver.
 */
bool preInitGraphicsDriver(const char *preferredDriver = nullptr);

/**
 * Return the SDL_WINDOW_* flags required by the active or resolved graphics driver.
 */
uint32_t getActiveGraphicsWindowFlags();

/**
 * Return capability flags for the active or resolved graphics driver.
 */
const GraphicsDriverCaps &getActiveGraphicsDriverCaps();

/**
 * Create the IDirect3D8 interface from the resolved graphics driver (with automatic fallback in "auto" mode).
 */
::IDirect3D8 *createDirect3D8(uint32_t sdkVersion, const char *preferredDriver = nullptr);

/**
 * Tear down resources owned by the active graphics driver (after IDirect3D8::Release()).
 */
void shutdownActiveGraphicsDriver();

/**
 * Query whether the active graphics driver can submit a rendered frame on the current tick.
 */
bool canSubmitFrame();

/**
 * Return the lowercase identifier of the active or resolved graphics driver.
 */
const char *getActiveGraphicsDriverName();

/**
 * Return the list of driver identifiers selectable in the options UI
 * (always starting with "auto" and excluding headless-only drivers).
 */
std::vector<const char *> getAvailableGraphicsDrivers();

/**
 * Return a human-readable label for a driver identifier ("auto", "dxvk", "d3d8to9", "d3d8", "webgpu", "null").
 */
const char *getGraphicsDriverDisplayName(const char *driverId);

/**
 * Probe whether a registered driver can run on the current platform/environment.
 * Writes an optional diagnostic reason to `reasonBuffer` on failure.
 */
bool probeGraphicsDriver(const char *driverId, char *reasonBuffer = nullptr, size_t reasonBufferSize = 0);

/**
 * Return the last diagnostic error message captured during probe/preInit/creation.
 * Never returns nullptr (returns "" when no error has been recorded).
 */
const char *getLastGraphicsDriverError();

/**
 * Backend-agnostic per-instance 3x4 affine transform (row-major Westwood Matrix3D layout).
 * GeneralsX @performance Mr. Meeseeks 26/12/2026 Wave 6.1 hardware rigid mesh instancing hook
 */
struct RigidInstanceMatrix
{
	float row0[4];
	float row1[4];
	float row2[4];
};

static_assert(sizeof(RigidInstanceMatrix) == 48);

/**
 * Backend-agnostic per-instance camera-space billboard quad data.
 * GeneralsX @performance Mr. Meeseeks 26/12/2026 Wave 6.3 GPU billboard particle expansion hook
 */
struct BillboardInstance
{
	float center[3];
	uint32_t color;
	float uvRect[4];
	float axes[4];
};

static_assert(sizeof(BillboardInstance) == 48);

/// Definitive Edition: one part of a batch. All parts of a batch share buffers, texture and render states, only the triangles and the places differ.
struct BatchPart
{
	uint32_t startIndex    = 0u;
	uint32_t indexCount    = 0u;
	uint32_t firstInstance = 0u; // the places of this part in the common list of matrices
	uint32_t instanceCount = 0u;
	int32_t baseVertex     = 0;  // is added to the base vertex of the index buffer
};

/**
 * Optional hook registered by D3D8Frontend devices so WW3D2 can submit instanced rigid draws
 * without depending on IGfxBackend headers or COM QueryInterface extensions.
 */
struct InstancedDrawHook
{
	void *deviceToken = nullptr;
	bool (*supportsGpuInstancing)(void *deviceToken) = nullptr;
	bool (*drawIndexedInstanced)(
		void *deviceToken,
		uint32_t primitiveType,
		uint32_t minVertexIndex,
		uint32_t numVertices,
		uint32_t startIndex,
		uint32_t primCount,
		const RigidInstanceMatrix *instances,
		uint32_t instanceCount) = nullptr;
	bool (*supportsGpuBillboardInstancing)(void *deviceToken) = nullptr;
	bool (*drawBillboardsInstanced)(
		void *deviceToken,
		const BillboardInstance *instances,
		uint32_t instanceCount) = nullptr;
	// Definitive Edition: many different parts with one change of state
	bool (*drawIndexedBatch)(
		void *deviceToken,
		uint32_t primitiveType,
		const BatchPart *parts,
		uint32_t partCount,
		const RigidInstanceMatrix *instances,
		uint32_t instanceCount) = nullptr;
	// Definitive Edition: figures whose vertices the graphics card moves with their bones. The vertices need three texture
	// coordinates in the second set, the third one is the number of the bone.
	bool (*canDrawSkins)(void *deviceToken) = nullptr;
	/// The bones of all figures one after the other, they lead into the world. They are kept until the next call.
	bool (*setBones)(void *deviceToken, const RigidInstanceMatrix *bones, uint32_t count) = nullptr;
	/// Like drawIndexedBatch, but every figure has the number of its first bone instead of a matrix.
	bool (*drawSkinnedBatch)(
		void *deviceToken,
		uint32_t primitiveType,
		const BatchPart *parts,
		uint32_t partCount,
		const uint32_t *firstBones,
		uint32_t figureCount) = nullptr;
};

void registerInstancedDrawHook(const InstancedDrawHook &hook);
void unregisterInstancedDrawHook(void *deviceToken);
bool supportsGpuInstancing(void *d3d8Device);
bool drawIndexedInstanced(
	void *d3d8Device,
	uint32_t primitiveType,
	uint32_t minVertexIndex,
	uint32_t numVertices,
	uint32_t startIndex,
	uint32_t primCount,
	const RigidInstanceMatrix *instances,
	uint32_t instanceCount);
bool drawIndexedBatch(
	void *d3d8Device,
	uint32_t primitiveType,
	const BatchPart *parts,
	uint32_t partCount,
	const RigidInstanceMatrix *instances,
	uint32_t instanceCount);
bool canDrawSkins(void *d3d8Device);
/// For tests that draw the same moment twice: move the skins on the processor, draw only the full models.
void setComparison(bool skinsOnProcessor, bool fullModels);
bool isComparingFullModels();
bool setBones(void *d3d8Device, const RigidInstanceMatrix *bones, uint32_t count);
bool drawSkinnedBatch(void *d3d8Device, uint32_t primitiveType, const BatchPart *parts, uint32_t partCount, const uint32_t *firstBones, uint32_t figureCount);
bool supportsGpuBillboardInstancing(void *d3d8Device);
bool drawBillboardsInstanced(
	void *d3d8Device,
	const BillboardInstance *instances,
	uint32_t instanceCount);

/**
 * Definitive Edition: effects for the 3D scene that Direct3D 8 does not know: light for every pixel, relief pictures,
 * shadow map, local lights on the ground, ambient occlusion. The types are those of IGfxBackend.h.
 */
namespace RHI
{
struct GfxScene;
struct GfxOcclusionParams;
class ILandscape;
}

/// Render states 240 to 247 hold the values of GfxVertexUniforms::cloth (as the bits of floats) for the meshes that wave.
constexpr uint32_t kClothRenderState = 240u;
/// Not 0: the triangles are a surface of water. Render states 244 to 246 hold the colour of its points without fog of war then, 243 is 0.
constexpr uint32_t kWaterRenderState = 248u;

struct ReliefImage
{
	uint32_t width = 0u;
	uint32_t height = 0u;
	uint32_t levels = 0u;
	bool isBC7 = false;           // otherwise 32 bit, red first
	const uint8_t *data = nullptr; // all levels one after the other
	size_t size = 0u;
	bool inArchive = false;       // the data stays where it is while the program runs
};

struct SceneHook
{
	void *deviceToken = nullptr;
	bool (*isSupported)(void *deviceToken) = nullptr;
	void (*setScene)(void *deviceToken, const RHI::GfxScene *scene) = nullptr;
	bool (*beginShadowMap)(void *deviceToken, uint32_t size) = nullptr;
	void (*endShadowMap)(void *deviceToken) = nullptr;
	bool (*drawGroundLight)(void *deviceToken) = nullptr;
	bool (*drawOcclusion)(void *deviceToken, const RHI::GfxOcclusionParams &params) = nullptr;
	void (*prepareWater)(void *deviceToken) = nullptr;
	bool (*setSmoothScene)(void *deviceToken, void *d3d8Surface) = nullptr;
	bool (*setRelief)(void *deviceToken, void *d3d8Texture, const char *name, const ReliefImage *image, bool snow) = nullptr;
	RHI::ILandscape *(*landscape)(void *deviceToken) = nullptr; // Landscape.h
	bool (*setMaterial)(void *deviceToken, void *d3d8Texture, const char *name, const ReliefImage *image) = nullptr;
	bool (*setFineDetails)(void *deviceToken, const uint8_t *const *layers, uint32_t count, uint32_t size) = nullptr;
	bool (*hasFineDetails)(void *deviceToken) = nullptr;
};

void registerSceneHook(const SceneHook &hook);
void unregisterSceneHook(void *deviceToken);
bool supportsSceneEffects(void *d3d8Device);
void setScene(void *d3d8Device, const RHI::GfxScene *scene);
bool beginShadowMap(void *d3d8Device, uint32_t size);
void endShadowMap(void *d3d8Device);
bool drawGroundLight(void *d3d8Device);
bool drawOcclusion(void *d3d8Device, const RHI::GfxOcclusionParams &params);
void prepareWater(void *d3d8Device);
/// The surface the scene is drawn to gets the smooth edges of the back buffer (option AntiAliasing). True: to be used together with the depth of the back buffer.
bool setSmoothScene(void *d3d8Device, void *d3d8Surface);
/// Without an image: only if a relief of this name is still loaded. Returns false if the texture has no relief afterwards.
/// Snow: the texture is that of the relief with snow on it and shines less.
bool setRelief(void *d3d8Device, void *d3d8Texture, const char *name, const ReliefImage *image, bool snow);
/// The numbers of the materials on a texture with a relief, for the fine detail near the camera. Images and names as above.
bool setMaterial(void *d3d8Device, void *d3d8Texture, const char *name, const ReliefImage *image);
/// The detail pictures that ground and objects share: BC7, size x size, all levels one after the other. Null: a layer that changes nothing.
bool setFineDetails(void *d3d8Device, const uint8_t *const *layers, uint32_t count, uint32_t size);
bool hasFineDetails(void *d3d8Device); // false after a lost device as well

/**
 * Reset internal selection and lifecycle state (for unit tests).
 */
void resetGraphicsDriverStateForTesting();

} // namespace Graphics
} // namespace Definitive
