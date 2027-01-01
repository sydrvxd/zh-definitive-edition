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

#include <gtest/gtest.h>

#include "GraphicsDriver/GraphicsDriver.h"

#ifdef SAGE_GFX_METAL
#include "MetalShaders.h"
#endif

#include <algorithm>
#include <cstring>
#include <vector>

namespace
{

#ifdef SAGE_GFX_METAL

TEST(MetalDriverTest, DescriptorRegisteredWithPriorityAliasAndUI)
{
	const auto &drivers = Definitive::Graphics::getRegisteredGraphicsDrivers();
	const auto it = std::find_if(drivers.begin(), drivers.end(), [](const Definitive::Graphics::GraphicsDriverDescriptor *desc) {
		return desc && std::strcmp(desc->id, "metal") == 0;
	});
	ASSERT_NE(it, drivers.end());
	const Definitive::Graphics::GraphicsDriverDescriptor *desc = *it;
	EXPECT_STREQ(desc->alias, "mtl");
	EXPECT_EQ(desc->defaultPriority, 100);
	EXPECT_TRUE(desc->selectableInUI);
	EXPECT_TRUE(desc->caps.needsHighPixelDensity);
	EXPECT_FALSE(desc->caps.needsVulkanLoader);
	EXPECT_STREQ(Definitive::Graphics::getGraphicsDriverDisplayName("metal"), "Metal (Native)");
	EXPECT_STREQ(Definitive::Graphics::getGraphicsDriverDisplayName("mtl"), "Metal (Native)");

	char reason[256] = "";
	EXPECT_TRUE(Definitive::Graphics::probeGraphicsDriver("metal", reason, sizeof(reason))) << reason;
}

TEST(MetalDriverTest, PacksVertexUniformBlockInColumnMajorLayout)
{
	Definitive::Graphics::RHI::GfxVertexUniforms src;
	src.worldViewProj[0] = 2.0f;
	src.worldViewProj[12] = -3.5f;
	src.world[12] = 7.0f;
	src.world[15] = 1.0f;
	src.lightingEnable = 1u;
	src.specularEnable = 1u;
	src.fogEnable = 1u;
	src.fogVertexMode = 3u;
	src.fogStart = 10.0f;
	src.fogEnd = 250.0f;
	src.lights[0].type = 3u;
	src.lights[0].enabled = 1u;
	src.lights[0].range = 500.0f;
	src.lights[0].falloff = 1.5f;
	src.lights[0].diffuse[0] = 0.75f;

	const Definitive::Graphics::Metal::MetalVertexUniformBlock block =
		Definitive::Graphics::Metal::packMetalVertexUniformBlock(
			src,
			Definitive::Graphics::Metal::kMetalFvfFlag_HasNormal |
			Definitive::Graphics::Metal::kMetalFvfFlag_HasDiffuse,
			1024.0f,
			768.0f);

	EXPECT_FLOAT_EQ(block.worldViewProj[0], 2.0f);
	EXPECT_FLOAT_EQ(block.worldViewProj[12], -3.5f);
	EXPECT_FLOAT_EQ(block.world[12], 7.0f);
	EXPECT_FLOAT_EQ(block.world[15], 1.0f);
	EXPECT_EQ(block.lightFlags[0], 1u);
	EXPECT_EQ(block.lightFlags[3], 1u);
	EXPECT_EQ(block.fogFlags[0], 1u);
	EXPECT_EQ(block.fogFlags[1], 3u);
	EXPECT_EQ(block.fogFlags[3],
		Definitive::Graphics::Metal::kMetalFvfFlag_HasNormal |
		Definitive::Graphics::Metal::kMetalFvfFlag_HasDiffuse);
	EXPECT_FLOAT_EQ(block.fogParams[0], 10.0f);
	EXPECT_FLOAT_EQ(block.fogParams[1], 250.0f);
	EXPECT_EQ(block.lights[0].meta[0], 3u);
	EXPECT_EQ(block.lights[0].meta[1], 1u);
	EXPECT_FLOAT_EQ(block.lights[0].attenuation[3], 500.0f);
	EXPECT_FLOAT_EQ(block.lights[0].spotAngles[2], 1.5f);
	EXPECT_FLOAT_EQ(block.lights[0].diffuse[0], 0.75f);
}

TEST(MetalDriverTest, ProvidesMetalShaderSourceWithExpectedEntryPoints)
{
	const char *source = Definitive::Graphics::Metal::getMetalShaderSource();
	ASSERT_NE(source, nullptr);
	EXPECT_NE(std::strstr(source, "canonical_vs"), nullptr);
	EXPECT_NE(std::strstr(source, "ffp_vs"), nullptr);
	EXPECT_NE(std::strstr(source, "ffp_instanced_vs"), nullptr);
	EXPECT_NE(std::strstr(source, "MetalRigidInstanceData"), nullptr);
	EXPECT_NE(std::strstr(source, "ffp_billboard_vs"), nullptr);
	EXPECT_NE(std::strstr(source, "MetalBillboardInstanceData"), nullptr);
	EXPECT_NE(std::strstr(source, "combiner_fs"), nullptr);
	EXPECT_NE(std::strstr(source, "combiner_no_discard_fs"), nullptr);
	EXPECT_NE(std::strstr(source, "combiner_fast_tex0_mod_fs"), nullptr);
	EXPECT_NE(std::strstr(source, "combiner_fast_diffuse_fs"), nullptr);
}

#endif // SAGE_GFX_METAL

} // namespace
