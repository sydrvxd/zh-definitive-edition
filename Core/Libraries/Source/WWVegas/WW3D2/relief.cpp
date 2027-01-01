// Definitive Edition: relief pictures "<texture>_nrm" with the normals and the gloss of a texture.
//
// <texture>_nrm.dds is a DDS file with the header "DX10" in the format BC7, <texture>_nrm.tga a picture with 32 bit.
// RGB = normal in the space of the texture (green points up in the picture), A = gloss.
//
// <texture>_mat.dds is a DDS file with the header "DX10" and 32 bit without compression, a quarter as wide as the texture:
// R = number of the material, G = 16 * log2(units that the width of the texture covers), B = direction of the grain, A = strength.

#include "WWLib/always.h"
#include "relief.h"

#include "dx8wrapper.h"
#include "texture.h"
#include "ww3d.h"
#include "WWLib/ffactory.h"
#include "WWLib/mappedpages.h"
#include "WWLib/WWFILE.h"
#include "GraphicsDriver/GraphicsDriver.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

namespace
{

namespace Gfx = Definitive::Graphics;

struct FileStruct
{
	std::vector<uint8_t> Copy;	// empty if the file lies in an archive, which stays in memory while the game runs
	const uint8_t * Data = nullptr;
	size_t Size = 0;
	FileStruct() = default;
	FileStruct(const FileStruct &) = delete;
	FileStruct & operator = (const FileStruct &) = delete;
	~FileStruct()
	{
		if (Data != nullptr && Copy.empty()) {
			mappedpages::release(Data, Size);
		}
	}
	const uint8_t & operator [] (size_t at) const { return Data[at]; }
};

struct PictureStruct
{
	FileStruct File;
	std::vector<uint8_t> Levels;	// the finished levels of a TGA file
	Gfx::ReliefImage Image;
};

uint32_t Read32(const uint8_t * at)
{
	return at[0] | (at[1] << 8) | (at[2] << 16) | ((uint32_t)at[3] << 24);
}

size_t Level_Size(const Gfx::ReliefImage & image, uint32_t level)
{
	const size_t w = std::max(1u, image.width >> level), h = std::max(1u, image.height >> level);
	return image.isBC7 ? (w + 3) / 4 * ((h + 3) / 4) * 16 : w * h * 4;
}

bool Read_File(const std::string & name, FileStruct & data)
{
	file_auto_ptr file(_TheFileFactory, name.c_str());
	if (!file->Is_Available() || !file->Open()) {
		return false;
	}
	const int size = file->Size();
	bool ok = size > 18;
	if (ok) {
		data.Data = static_cast<const uint8_t *>(file->Peek_Memory());
		data.Size = size;
		if (data.Data == nullptr) {
			data.Copy.resize(size);
			data.Data = data.Copy.data();
			ok = file->Read(data.Copy.data(), size) == size;
		}
	}
	file->Close();
	return ok;
}

bool Load_DDS(const std::string & name, PictureStruct & picture)
{
	FileStruct & file = picture.File;
	Gfx::ReliefImage & image = picture.Image;
	if (!Read_File(name, file) || file.Size < 148 || std::memcmp(file.Data, "DDS ", 4) != 0 || std::memcmp(&file[84], "DX10", 4) != 0) {
		return false;
	}
	const uint32_t format = Read32(&file[128]);
	if (format != 98 && format != 99 && format != 28) { // DXGI_FORMAT_BC7_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM
		return false;
	}
	image.isBC7 = format != 28;
	image.height = Read32(&file[12]);
	image.width = Read32(&file[16]);
	image.levels = std::max(1u, Read32(&file[28]));
	if (image.width == 0 || image.height == 0 || image.width > 8192 || image.height > 8192 || image.levels > 14) {
		return false;
	}
	size_t size = 0;
	for (uint32_t level = 0; level < image.levels; ++level) {
		size += Level_Size(image, level);
	}
	image.data = file.Data + 148;
	image.size = file.Size - 148;
	return size <= image.size;
}

bool Load_TGA(const std::string & name, PictureStruct & picture)
{
	FileStruct & file = picture.File;
	if (!Read_File(name, file) || file[1] != 0 || (file[2] != 2 && file[2] != 10) || file[16] != 32) {
		return false;
	}
	Gfx::ReliefImage & image = picture.Image;
	image.width = file[12] | (file[13] << 8);
	image.height = file[14] | (file[15] << 8);
	if (image.width == 0 || image.height == 0 || image.width > 8192 || image.height > 8192) {
		return false;
	}
	image.levels = 1 + (uint32_t)std::floor(std::log2((float)std::max(image.width, image.height)));
	size_t total = 0;
	for (uint32_t level = 0; level < image.levels; ++level) {
		total += Level_Size(image, level);
	}
	std::vector<uint8_t> & out = picture.Levels;
	out.assign(total, 0);
	const bool from_top = (file[17] & 0x20) != 0;
	const size_t count = (size_t)image.width * image.height;
	size_t at = 18 + file[0], pixel = 0;
	auto put = [&](const uint8_t * bgra) {
		const size_t x = pixel % image.width, y = pixel / image.width;
		uint8_t * to = &out[((from_top ? y : image.height - 1 - y) * image.width + x) * 4];
		to[0] = bgra[2];
		to[1] = bgra[1];
		to[2] = bgra[0];
		to[3] = bgra[3];
		++pixel;
	};
	while (pixel < count) {
		size_t run = count, same = 0;
		if (file[2] == 10) {
			if (at >= file.Size) return false;
			same = file[at] & 0x80;
			run = (file[at++] & 0x7f) + 1;
		}
		for (size_t i = 0; i < run && pixel < count; ++i) {
			if (at + 4 > file.Size) return false;
			put(&file[at]);
			if (!same) at += 4;
		}
		if (same) at += 4;
	}
	// the smaller pictures: average of four points, the normals keep their length
	const uint8_t * from = out.data();
	uint8_t * to = out.data() + Level_Size(image, 0);
	for (uint32_t level = 1; level < image.levels; ++level) {
		const uint32_t fw = std::max(1u, image.width >> (level - 1)), fh = std::max(1u, image.height >> (level - 1));
		const uint32_t w = std::max(1u, image.width >> level), h = std::max(1u, image.height >> level);
		for (uint32_t y = 0; y < h; ++y) {
			for (uint32_t x = 0; x < w; ++x) {
				float sum[4] = { 0, 0, 0, 0 };
				for (uint32_t i = 0; i < 4; ++i) {
					const uint8_t * p = from + (std::min(y * 2 + (i >> 1), fh - 1) * fw + std::min(x * 2 + (i & 1), fw - 1)) * 4;
					for (int c = 0; c < 3; ++c) sum[c] += p[c] / 127.5f - 1.0f;
					sum[3] += p[3] * 0.25f;
				}
				const float length = std::max(std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]), 0.001f);
				uint8_t * q = to + (y * w + x) * 4;
				for (int c = 0; c < 3; ++c) q[c] = (uint8_t)std::clamp((sum[c] / length + 1.0f) * 127.5f + 0.5f, 0.0f, 255.0f);
				q[3] = (uint8_t)(sum[3] + 0.5f);
			}
		}
		from = to;
		to += Level_Size(image, level);
	}
	image.isBC7 = false;
	image.data = out.data();
	image.size = out.size();
	return true;
}

/// Weaker computers use smaller textures, the relief follows.
void Reduce(Gfx::ReliefImage & image)
{
	for (int i = WW3D::Get_Texture_Reduction(); i > 0 && image.levels > 1 && std::min(image.width, image.height) > 64; --i) {
		const size_t size = Level_Size(image, 0);
		image.data += size;
		image.size -= size;
		image.width /= 2;
		image.height /= 2;
		--image.levels;
	}
}

} // namespace

bool Load_Fine_Details()
{
	IDirect3DDevice8 * device = DX8Wrapper::_Get_D3D_Device8();
	if (!Gfx::supportsSceneEffects(device)) {
		return false;
	}
	if (Gfx::hasFineDetails(device)) {
		return true;
	}
	static bool failed = false; // the files are missing, so they are searched only once
	if (failed) {
		return false;
	}
	constexpr unsigned kLayers = 32;
	PictureStruct pictures[kLayers];
	const uint8_t * layers[kLayers] = {};
	unsigned count = 0;
	uint32_t size = 0;
	for (unsigned i = 0; i < kLayers; ++i) {
		const Gfx::ReliefImage & image = pictures[i].Image;
		if (!Load_DDS("Art\\Ground\\detail" + std::to_string(i) + ".dds", pictures[i]) || !image.isBC7 || image.width != image.height ||
			(size != 0 && image.width != size) || (image.width >> (image.levels - 1)) != 1) {
			continue;
		}
		size = image.width;
		layers[i] = image.data;
		count = i + 1;
	}
	failed = count == 0;
	if (failed) {
		fprintf(stderr, "[RELIEF] no fine detail near the camera: Art\\Ground\\detail<n>.dds is missing\n");
	}
	return !failed && Gfx::setFineDetails(device, layers, count, size);
}

void Attach_Relief(TextureClass * texture, const char * name)
{
	IDirect3DDevice8 * device = DX8Wrapper::_Get_D3D_Device8();
	IDirect3DTexture8 * d3d_texture = texture ? texture->Peek_D3D_Texture() : nullptr;
	if (!d3d_texture || !name || !Gfx::supportsSceneEffects(device)) {
		return;
	}
	std::string base = name;
	const size_t color = base.rfind('#'); // #colour#name
	if (color != std::string::npos) base.erase(0, color + 1);
	const size_t folder = base.find_last_of("/\\");
	if (folder != std::string::npos) base.erase(0, folder + 1);
	const size_t dot = base.rfind('.');
	if (dot != std::string::npos) base.erase(dot);
	std::transform(base.begin(), base.end(), base.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	if (base.empty() || base[0] == '!') {
		return;
	}
	static std::unordered_set<std::string> missing; // so that every name is searched only once
	auto attach_material = [&](const std::string & of) {
		const std::string file = of + "_mat";
		if (missing.count(file) != 0 || Gfx::setMaterial(device, d3d_texture, file.c_str(), nullptr)) {
			return;
		}
		PictureStruct picture;
		const bool loaded = Load_DDS(file + ".dds", picture);
		picture.Image.inArchive = loaded && picture.File.Copy.empty();
		if (!loaded || picture.Image.isBC7 || !Load_Fine_Details() ||
			!Gfx::setMaterial(device, d3d_texture, file.c_str(), &picture.Image)) {
			missing.insert(file);
		}
	};
	auto attach = [&](const std::string & of, bool snow) {
		if (missing.count(of) != 0) {
			return false;
		}
		const std::string file = of + "_nrm";
		if (Gfx::setRelief(device, d3d_texture, file.c_str(), nullptr, snow)) {
			attach_material(of);
			return true;
		}
		PictureStruct picture;
		if (!Load_DDS(file + ".dds", picture) && !Load_TGA(file + ".tga", picture)) {
			missing.insert(of);
			return false;
		}
		Reduce(picture.Image);
		picture.Image.inArchive = picture.File.Copy.empty() && picture.Levels.empty();
		if (!Gfx::setRelief(device, d3d_texture, file.c_str(), &picture.Image, snow)) {
			return false;
		}
		attach_material(of);
		return true;
	};
	if (!attach(base, false) && base.size() > 4 && base.back() == 's') {
		attach(base.substr(0, base.size() - 1), true); // the same building with snow on it
	}
}
