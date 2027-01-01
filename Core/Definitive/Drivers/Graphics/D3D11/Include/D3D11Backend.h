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
//  D3D11Backend.h
//  IGfxBackend implementation backed by native Windows Direct3D 11 (PIMPL)
//  GeneralsX @feature Antigravity 10/12/2026 Phase 3D Direct3D 11 backend
//
////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "GraphicsDriver/IGfxBackend.h"

#include <cstddef>
#include <memory>
#include <string>

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

bool probeD3D11Support(char *reasonBuffer, size_t reasonSize);

class D3D11Backend final : public RHI::IGfxBackend
{
public:
	explicit D3D11Backend(std::string *externalErrorSink = nullptr);
	~D3D11Backend() override;

	bool initializeAdapter() override;
	RHI::GfxAdapterInfo queryAdapterInfo() const override;

	bool createDevice(const RHI::GfxSwapchainDesc &desc) override;
	void destroyDevice() override;
	bool resetDevice(const RHI::GfxSwapchainDesc &desc) override;
	bool canSubmitFrame() const override;
	bool isDeviceLost() const override;

	bool setBones(const RHI::GfxRigidInstanceData *bones, uint32_t count) override;
	bool supportsCustomPixelShaders() const override { return true; }
	RHI::PixelShaderHandle createPixelShader(const uint32_t *bytecode, uint32_t dwordCount) override;
	void destroyPixelShader(RHI::PixelShaderHandle handle) override;

	bool supportsCustomVertexShaders() const override { return true; }
	RHI::VertexShaderHandle createVertexShader(const uint32_t *decl, uint32_t declDwords, const uint32_t *func, uint32_t funcDwords) override;
	void destroyVertexShader(RHI::VertexShaderHandle handle) override;

	RHI::TextureHandle createTexture(const RHI::GfxTextureDesc &desc) override;
	RHI::TextureHandle createTextureFromFile(const RHI::GfxTextureDesc &desc, const uint8_t *data, size_t size) override;
	size_t fileTextureBytes(RHI::TextureHandle handle) const override;
	void destroyTexture(RHI::TextureHandle handle) override;
	bool uploadTextureMip(
		RHI::TextureHandle handle,
		uint32_t mipLevel,
		uint32_t width,
		uint32_t height,
		const uint8_t *data,
		uint32_t rowPitch,
		uint32_t rowCount) override;
	bool copyTexture(
		RHI::TextureHandle src,
		uint32_t srcMip,
		const RHI::GfxRect *srcRect,
		RHI::TextureHandle dst,
		uint32_t dstMip,
		uint32_t dstX,
		uint32_t dstY) override;
	uint32_t deviceNumber() const override;
	bool canReadBackLevels() const override { return true; }
	bool readbackLevels(RHI::TextureHandle src, uint8_t *const *levels, const uint32_t *rowPitches, const uint32_t *rowCounts, uint32_t levelCount) override;
	bool readbackTexture(
		RHI::TextureHandle src,
		uint32_t srcMip,
		const RHI::GfxRect *srcRect,
		uint8_t *outBuffer,
		uint32_t outRowPitch) override;
	void setGammaRamp(const uint16_t red[256], const uint16_t green[256], const uint16_t blue[256]) override;

	static bool canSubmitFrameActive();

	bool beginPass(
		const RHI::GfxRenderTargetBinding &target,
		const RHI::GfxViewport &viewport,
		const RHI::GfxClearParams &clear) override;
	void endPass() override;
	void setViewport(const RHI::GfxViewport &viewport) override;

	bool drawVertices(
		const RHI::GfxPipelineState &pipeline,
		const RHI::GfxDrawBindings &bindings,
		const RHI::GfxCanonicalVertex *vertices,
		uint32_t vertexCount,
		const uint32_t *indices,
		uint32_t indexCount) override;

	RHI::BufferHandle createBuffer(const RHI::GfxBufferDesc &desc) override;
	void destroyBuffer(RHI::BufferHandle handle) override;
	bool updateBuffer(
		RHI::BufferHandle handle,
		uint32_t offsetBytes,
		const void *data,
		uint32_t sizeBytes,
		RHI::GfxBufferUpdateMode mode) override;
	void *mapBuffer(
		RHI::BufferHandle handle,
		uint32_t offsetBytes,
		uint32_t sizeBytes,
		RHI::GfxBufferUpdateMode mode) override;
	void unmapBuffer(RHI::BufferHandle handle) override;
	bool drawGpuBuffers(const RHI::GfxGpuDrawDesc &draw) override;
	bool drawGpuBillboards(const RHI::GfxBillboardDrawDesc &draw) override;
	bool loadEffectSheets(const Effects::Sheets &sheets) override;
	bool drawEffects(const Effects::Frame &frame) override;

	// Definitive Edition: see D3D11SceneLight.h
	void setScene(const RHI::GfxScene *scene) override;
	bool setFineDetails(const uint8_t *const *layers, uint32_t count, uint32_t size) override;
	bool hasFineDetails() const override;
	bool beginShadowMap(uint32_t size) override;
	void endShadowMap() override;
	bool drawGroundLight(const RHI::GfxSceneCamera &camera) override;
	bool drawOcclusion(const RHI::GfxSceneCamera &camera, const RHI::GfxOcclusionParams &params) override;
	RHI::ILandscape *landscape() override;
	void prepareWater(const RHI::GfxSceneCamera &camera) override;
	bool setSmoothScene(RHI::TextureHandle picture) override;

	bool present() override;

	const std::string &lastError() const;

	struct Impl;

private:
	std::unique_ptr<Impl> m_impl;
};

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
