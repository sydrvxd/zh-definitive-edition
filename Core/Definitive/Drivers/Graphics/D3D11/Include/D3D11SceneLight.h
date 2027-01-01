// Definitive Edition: light for every pixel with relief, gloss and reflections, shadow map, local lights on the ground
// and ambient occlusion for the Direct3D 11 driver.
#pragma once

#include "GraphicsDriver/IGfxBackend.h"

#include <d3d11.h>

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

const char *getClothHlsl();      // the movement of cloth, for vertex and pixel shaders
const char *getLitSurfaceHlsl(); // lightSurface() and addShine() for the pixel shaders of the combiner

class D3D11SceneLight
{
public:
	using Compiler = std::function<bool(const char *tag, const char *source, const char *target, std::vector<uint8_t> &dxbc)>;

	/// Everything that is missing afterwards is simply not used, the picture is drawn like in the original then.
	bool create(ID3D11Device *device, ID3D11DeviceContext *context, const Compiler &compile);
	void release();
	void releaseTargets();     // after a change of the size
	void bindShared(ID3D11Buffer *vertexUniforms); // slots that no other code touches

	bool isReady() const { return m_ready; }
	bool hasScene() const { return m_hasScene; }
	ID3D11PixelShader *litShader(uint8_t combinerVariant, bool relief) const;
	void bindRelief(ID3D11ShaderResourceView *relief);
	void bindMaterial(ID3D11ShaderResourceView *material); // null: no fine detail
	/// The detail pictures that ground and objects share, BC7 with all levels one after the other; null = layer that changes nothing.
	bool setFineDetails(const uint8_t *const *layers, uint32_t count, uint32_t size);
	bool hasFineDetails() const { return m_detailsSRV != nullptr; }

	void setScene(const RHI::GfxScene *scene);
	bool beginShadowMap(uint32_t size);
	void endShadowMap();
	bool isShadowMapActive() const { return m_shadowMapActive; }
	ID3D11RasterizerState *shadowRasterizer() const { return m_shadowRasterizer; }

	/// The depth belongs to the target; samples is 1 or 4. The caller binds its own states again afterwards.
	bool drawGroundLight(ID3D11RenderTargetView *target, ID3D11ShaderResourceView *depth, uint32_t samples, const RHI::GfxSceneCamera &camera);
	bool drawOcclusion(ID3D11RenderTargetView *target, ID3D11ShaderResourceView *depth, uint32_t samples, uint32_t width, uint32_t height,
		const RHI::GfxSceneCamera &camera, const RHI::GfxOcclusionParams &params);
	/// Before the water: copies what is drawn so far for the reflections, but only if there was water in the last picture.
	/// Returns true if the caller has to bind its states again.
	bool prepareWater(ID3D11RenderTargetView *target, ID3D11ShaderResourceView *depth, uint32_t samples, uint32_t width, uint32_t height,
		const RHI::GfxSceneCamera &camera);
	ID3D11PixelShader *waterShader() { m_waterSeen = true; return m_waterReady ? m_waterPS : nullptr; }

private:
	struct alignas(16) SceneBlock // cbuffer Scene in SceneSharedHlsl.h
	{
		float toShadow[3][4];
		float shadowInfo[4];
		float shadowColor[4];
		float sun[4];
		float sky[4];
		float horizon[4];
		float ground[4];
		float lightInfo[4];
		float sunColor[4];
		float ambient[4];
		float wind[4];
		float lightPos[RHI::GfxScene::kMaxLights][4];
		float lightColor[RHI::GfxScene::kMaxLights][4];
	};
	struct alignas(16) ScreenBlock
	{
		float viewRows[3][4];
		float project[4]; // P11, P22, P13, P23
		float depth[4];   // P33, P34, P43, 0
		float viewport[4];
		float size[4];    // width, height of the half picture and their inverse
		float occlusion[4]; // for the water: 1 / size of the copy of the scene, 1 = the copy is there
		float direction[4];
	};
	struct Target
	{
		ID3D11Texture2D *texture = nullptr;
		ID3D11RenderTargetView *rtv = nullptr;
		ID3D11ShaderResourceView *srv = nullptr;
	};

	bool drawHalfDepth(ScreenBlock &block, ID3D11ShaderResourceView *depth, uint32_t samples, uint32_t width, uint32_t height);
	bool createWaves();
	void bindWater();
	bool createTarget(Target &target, uint32_t width, uint32_t height, DXGI_FORMAT format);
	static void releaseTarget(Target &target);
	bool upload(ID3D11Buffer *buffer, const void *data, size_t size);
	void fillScreenBlock(ScreenBlock &block, const RHI::GfxSceneCamera &camera) const;
	void prepareScreenPass(const D3D11_VIEWPORT &viewport);
	void screenPass(ID3D11RenderTargetView *target, ID3D11PixelShader *shader, ID3D11BlendState *blend, std::initializer_list<ID3D11ShaderResourceView *> inputs);

	ID3D11Device *m_device = nullptr;
	ID3D11DeviceContext *m_context = nullptr;
	bool m_ready = false;
	bool m_hasScene = false;
	bool m_shadowMapActive = false;
	bool m_shadowMapValid = false;

	std::array<std::array<ID3D11PixelShader *, 2>, 3> m_lit = {}; // full, without discard, only texture 0
	ID3D11VertexShader *m_screenVS = nullptr;
	std::array<ID3D11PixelShader *, 2> m_groundPS = {}; // one sample, four samples
	std::array<ID3D11PixelShader *, 2> m_halfDepthPS = {};
	std::array<ID3D11PixelShader *, 2> m_applyPS = {};
	ID3D11PixelShader *m_occlusionPS = nullptr;
	ID3D11PixelShader *m_blurPS = nullptr;
	ID3D11Buffer *m_sceneCB = nullptr;
	ID3D11Buffer *m_screenCB = nullptr;
	SceneBlock m_scene = {};

	ID3D11Texture2D *m_shadowTexture = nullptr;
	ID3D11DepthStencilView *m_shadowDSV = nullptr;
	ID3D11ShaderResourceView *m_shadowSRV = nullptr;
	uint32_t m_shadowSize = 0u;
	ID3D11SamplerState *m_shadowSampler = nullptr;
	ID3D11RasterizerState *m_shadowRasterizer = nullptr;
	ID3D11RasterizerState *m_screenRasterizer = nullptr;
	ID3D11DepthStencilState *m_noDepth = nullptr;
	ID3D11BlendState *m_blendGround = nullptr;   // result = 2 * shader * picture
	ID3D11BlendState *m_blendMultiply = nullptr; // result = shader * picture
	ID3D11ShaderResourceView *m_boundRelief = nullptr;
	ID3D11ShaderResourceView *m_boundMaterial = nullptr;
	ID3D11ShaderResourceView *m_detailsSRV = nullptr;
	ID3D11SamplerState *m_detailSampler = nullptr;

	Target m_halfDepth;
	Target m_occlusion[2];
	uint32_t m_halfWidth = 0u;
	uint32_t m_halfHeight = 0u;
	bool m_halfDepthDrawn = false; // in this picture

	ID3D11PixelShader *m_waterPS = nullptr;
	ID3D11Texture2D *m_wavesTexture = nullptr;
	ID3D11ShaderResourceView *m_wavesSRV = nullptr;
	ID3D11SamplerState *m_waveSampler = nullptr;
	ID3D11SamplerState *m_copySampler = nullptr;
	Target m_sceneCopy;
	bool m_waterSeen = false;
	bool m_waterReady = false;
};

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
