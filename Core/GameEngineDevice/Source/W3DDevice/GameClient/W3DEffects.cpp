/*
**	Definitive Edition: Detailed smoke, fire, dust, sparks and debris, see W3DEffects.h.
**
**	All pictures and all settings come from one file in Packs/Effects.pack, made by Tools/EffectMaker. Without it the game draws the
**	old pictures.
*/

#include "Common/FileSystem.h"
#include "Common/file.h"
#include "Common/FramePacer.h"
#include "Common/GameLOD.h"
#include "Common/GlobalData.h"
#include "GameClient/GameClient.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/TerrainLogic.h"
#include "GraphicsDriver/Effects.h"
#include "GraphicsDriver/SceneShared.h"
#include "W3DDevice/GameClient/BaseHeightMap.h"
#include "W3DDevice/GameClient/W3DEffects.h"
#include "W3DDevice/GameClient/W3DParticleSys.h"
#include "WW3D2/camera.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/rinfo.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <map>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

extern "C" int uncompress(unsigned char *to, unsigned long *toSize, const unsigned char *from, unsigned long fromSize); // zlib, its header collides with BaseTypes.h

namespace FX = Definitive::Graphics::Effects;

namespace
{

const float FRAMES_PER_SECOND = 30.0f; // of the particles

/// How one picture of the original is drawn. Lies like this in the file.
struct Look
{
	char picture[32];         ///< small letters without extension; "#name" is a particle system
	uint8_t first, variants;  ///< materials
	uint8_t flags, shape;
	float speed;              ///< frames of the animation per second
	float size;               ///< width of the new picture compared with the old one
	float soft;               ///< part of the size over which it fades out in front of things
	float light;              ///< strength of the light on the surroundings
	float heat;               ///< shimmer above it
	float wind;               ///< how far it gets carried away
	float wear;               ///< how much it frays out in its last third
};
static_assert(sizeof(Look) == 64);
enum LookFlags { LOOK_ONCE = 1, LOOK_NO_MIRROR = 2 };

struct Header { char id[4]; uint32_t version, width, slices, mips, motionWidth, materials, looks, billows; };

enum State { NOT_LOADED, LOADING, READY, OFF };
std::atomic<int> s_state = NOT_LOADED;
std::atomic<bool> s_stopLoading = false;
bool s_isNewDevice = false;             ///< the graphics device was reset since the last try to load
std::vector<char> s_file;
std::vector<FX::Material> s_materials;
std::vector<Look> s_looks;
std::unordered_map<std::string, const Look *> s_lookOf;
std::unordered_map<const ParticleSystemTemplate *, const Look *> s_lookOfTemplate;

/// Light of one fire, collected from all of its particles.
struct Glow { Vector3 pos = Vector3(0, 0, 0), color = Vector3(0, 0, 0); float weight = 0.0f, size = 0.0f, heat = 0.0f; };

struct Ordered { float depth; uint32_t index; };

/// A cloud, a drop or a flash of play(). Its way is computed from its age, so nothing has to be moved.
struct Puff
{
	const Look *look;
	Vector3 pos, speed;
	float born, life, size, grown;  ///< in seconds; width at the beginning and in the end
	float drag, fall;
	float color[3], alpha;          ///< alpha 0: only adds light
	uint32_t dice;
};
const size_t MAX_PUFFS = 600;
std::vector<Puff> s_puffs;
uint32_t s_dice = 1;                    // own random numbers, the game knows nothing about them

std::vector<FX::Sprite> s_flat, s_sprites, s_sorted, s_heat;
std::vector<Ordered> s_order;
std::vector<Glow> s_glows;
std::vector<FX::Cloud> s_clouds;
Vector3 s_eye, s_forward;
float s_phase = 0.0f, s_seconds = 0.0f;
bool s_isUseless = false;

/// The loader gives its pictures to the graphics device. So it has to be finished before that one is reset, replaced or closed, and before the program ends.
class Loader : public DX8_CleanupHook
{
public:
	~Loader() { stop(); }
	void ReleaseResources() override
	{
		stop();
		s_isNewDevice = true;
	}
	void ReAcquireResources() override {}

	void stop()
	{
		if (!m_thread.joinable())
			return;
		s_stopLoading = true;
		m_thread.join();
		s_stopLoading = false;
	}

	std::thread m_thread;
};
Loader s_loader; // the last one of all these variables, so it ends before the others are gone

uint32_t mix(uint32_t x) // well distributed bits of a number
{
	x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu;
	return x ^ x >> 16;
}
float part(uint32_t x) { return (x & 0xffff) / 65536.0f; }

/// Unpacks the pictures and hands them over to the graphics card. False: not possible, or stopped.
bool unpackSheets(void *device, uint32_t skip)
{
	const Header &h = *(const Header *)s_file.data();
	const char *p = s_file.data() + sizeof(Header) + h.materials * sizeof(FX::Material) + h.looks * sizeof(Look);
	std::vector<uint32_t> sizes(h.slices + 1); // the last one are the billows
	memcpy(sizes.data(), p, sizes.size() * 4);
	p += sizes.size() * 4;
	std::vector<const char *> packed;
	for (uint32_t size : sizes)
	{
		packed.push_back(p);
		p += size;
	}
	size_t bytes = 0;
	std::vector<size_t> offsets;
	for (uint32_t i = 0; i < h.mips; ++i)
	{
		offsets.push_back(bytes);
		bytes += (size_t)(h.width >> i) * (h.width >> i);
	}
	offsets.push_back(bytes);
	bytes += (size_t)h.motionWidth * h.motionWidth * 2;
	std::vector<std::vector<char>> slices(h.slices + 1);
	std::atomic<uint32_t> next = 0;
	std::atomic<bool> ok = p <= s_file.data() + s_file.size();
	const auto work = [&]
	{
		try
		{
			for (uint32_t i; ok && !s_stopLoading && (i = next++) <= h.slices;)
			{
				const size_t whole = i < h.slices ? bytes : (size_t)h.billows * h.billows * h.billows * 4;
				slices[i].resize(whole);
				unsigned long size = (unsigned long)whole;
				if (uncompress((unsigned char *)slices[i].data(), &size, (const unsigned char *)packed[i], sizes[i]) != 0 || size != whole)
					ok = false;
			}
		}
		catch (const std::exception &)
		{
			ok = false; // no memory left
		}
	};
	std::vector<std::thread> helpers;
	helpers.reserve(8);
	try
	{
		for (unsigned i = 1; i < std::clamp(std::thread::hardware_concurrency(), 2u, 8u); ++i)
			helpers.emplace_back(work);
	}
	catch (const std::exception &)
	{
		// then with fewer helpers
	}
	work();
	for (std::thread &t : helpers)
		t.join();
	if (!ok || s_stopLoading)
		return false;
	std::vector<const void *> data;
	for (uint32_t s = 0; s < h.slices; ++s)
		for (size_t i = skip; i < offsets.size(); ++i)
			data.push_back(slices[s].data() + offsets[i]);
	const FX::Sheets sheets = { h.width >> skip, h.slices, h.mips - skip, h.motionWidth, data.data(), h.billows, slices[h.slices].data() };
	return FX::loadSheets(device, sheets);
}

/// The work of the loader, in the background.
void unpack(void *device, uint32_t skip)
{
	bool ok = false;
	try
	{
		ok = unpackSheets(device, skip);
	}
	catch (const std::exception &)
	{
		// no memory left
	}
	std::vector<char>().swap(s_file);
	fprintf(stderr, "[Definitive] effects: %s\n", ok ? "ready" : s_stopLoading ? "loading stopped" : "not possible, using the old pictures");
	s_state = ok ? READY : OFF;
}

void load(void *device)
{
	const char *const off = getenv("DEFINITIVE_EFFECTS");
	s_loader.stop();
	s_isNewDevice = false;
	s_state = OFF;
	if (off != nullptr && strcmp(off, "0") == 0)
		return;
	File *file = TheFileSystem->openFile("Data\\Effects\\Effects.bin", File::READ | File::BINARY);
	if (file == nullptr)
		return;
	s_file.resize(file->size());
	const bool ok = file->read(s_file.data(), (Int)s_file.size()) == (Int)s_file.size();
	file->close();
	const Header &h = *(const Header *)s_file.data();
	if (!ok || s_file.size() < sizeof(Header) || memcmp(h.id, "ZHFX", 4) != 0 || h.version != 2 || h.materials > FX::MAX_MATERIALS)
		return;
	const char *p = s_file.data() + sizeof(Header);
	s_materials.assign((const FX::Material *)p, (const FX::Material *)p + h.materials);
	p += h.materials * sizeof(FX::Material);
	s_puffs.clear(); // they point to the looks
	s_lookOfTemplate.clear();
	s_lookOf.clear();
	s_looks.assign((const Look *)p, (const Look *)p + h.looks);
	for (const Look &look : s_looks)
		s_lookOf[std::string(look.picture, strnlen(look.picture, sizeof(look.picture)))] = &look;
	DX8Wrapper::AddCleanupHook(&s_loader);
	s_state = LOADING;
	try
	{
		s_loader.m_thread = std::thread(unpack, device, TheGlobalData->m_textureReductionFactor > 0 ? 1u : 0u); // small textures: a quarter of the memory
	}
	catch (const std::exception &)
	{
		std::vector<char>().swap(s_file);
		s_state = OFF;
	}
}

const Look *findLook(ParticleSystem *system)
{
	const ParticleSystemTemplate *type = system->getTemplate();
	const auto known = s_lookOfTemplate.find(type);
	if (type != nullptr && known != s_lookOfTemplate.end())
		return known->second;
	AsciiString name = system->getParticleTypeName();
	name.toLower();
	std::string picture = name.str();
	if (picture.size() > 4 && picture[picture.size() - 4] == '.')
		picture.resize(picture.size() - 4);
	auto it = type != nullptr ? s_lookOf.find("#" + std::string(type->getName().str())) : s_lookOf.end();
	if (it == s_lookOf.end())
		it = s_lookOf.find(picture);
	const Look *look = it != s_lookOf.end() ? it->second : nullptr;
	if (type != nullptr)
		s_lookOfTemplate[type] = look;
	return look;
}

float roll(float low, float high) { return low + (high - low) * part(s_dice = mix(s_dice + 0x9e3779b9u)); }

const Look *lookNamed(const char *picture)
{
	const auto it = s_lookOf.find(picture);
	return it != s_lookOf.end() ? it->second : nullptr;
}

/// color: the one that shall be seen; the picture has already one of its own.
void addPuff(const char *picture, Puff p, const Vector3 &color)
{
	p.look = lookNamed(picture);
	if (p.look == nullptr || s_puffs.size() >= MAX_PUFFS)
		return;
	const float *tint = s_materials[p.look->first].tint;
	const float own[3] = { color.X, color.Y, color.Z };
	for (int i = 0; i < 3; ++i)
		p.color[i] = p.alpha > 0.0f ? own[i] / std::max(tint[i], 0.05f) : own[i];
	p.born = s_seconds;
	p.dice = s_dice = mix(s_dice + 0x9e3779b9u);
	s_puffs.push_back(p);
}

void drawPuffs()
{
	std::erase_if(s_puffs, [](const Puff &p) { return s_seconds >= p.born + p.life || s_seconds < p.born; });
	for (const Puff &p : s_puffs)
	{
		const float t = s_seconds - p.born, k = t / p.life, way = p.drag > 0.0f ? (1.0f - expf(-p.drag * t)) / p.drag : t;
		const float fade = std::min(t * 20.0f, 1.0f) * (1.0f - k) * (p.alpha > 0.0f ? 1.0f : 1.0f - k);
		const uint32_t material = p.look->first + (p.dice & 0xff) % p.look->variants;
		const float last = s_materials[material].frames - 1.0f, angle = part(p.dice >> 4) * 6.2832f;
		FX::Sprite s = {};
		s.pos[0] = p.pos.X + p.speed.X * way;
		s.pos[1] = p.pos.Y + p.speed.Y * way;
		s.pos[2] = p.pos.Z + p.speed.Z * way - p.fall * t * t * 0.5f;
		s.size = (p.size + (p.grown - p.size) * sqrtf(k)) * p.look->size;
		for (int i = 0; i < 3; ++i)
			s.color[i] = p.color[i] * fade * (p.alpha > 0.0f ? p.alpha : 1.0f);
		s.color[3] = p.alpha * fade;
		s.spin[0] = cosf(angle);
		s.spin[1] = sinf(angle);
		s.frame = last * std::min(part(p.dice >> 9) * 0.5f + k * 0.5f, 1.0f);
		s.kind = material | (p.dice >> 8 & 1 ? FX::SPRITE_MIRROR : 0);
		s.stretch = 1.0f;
		s.soft = std::clamp(s.size * p.look->soft, 0.3f, 8.0f);
		s.wear = std::clamp((k - 0.4f) * 1.6f, 0.0f, 1.0f) * p.look->wear;
		s_sprites.push_back(s);
	}
}

} // namespace

bool W3DEffects::isReady() { return s_state == READY; }

bool W3DEffects::play(const char *name, const float *pos, const float *speed, float size)
{
	const bool isDust = strcmp(name, "ImpactDust") == 0, isTrail = strcmp(name, "TrailSmoke") == 0;
	if (!isDust && !isTrail && strcmp(name, "ImpactSparks") != 0)
		return false;
	if (s_state != READY)
		return true;
	const Vector3 at(pos[0], pos[1], pos[2]), moving = speed != nullptr ? Vector3(speed[0], speed[1], speed[2]) : Vector3(0, 0, 0);
	size = std::clamp(size, 0.5f, 40.0f);
	const float hard = std::clamp(moving.Length() / 60.0f, 0.35f, 1.0f); // a slow piece hardly raises any dust
	if (isTrail)
	{
		addPuff("exsmokepuff", { nullptr, at, moving * 0.08f + Vector3(roll(-1, 1), roll(-1, 1), roll(1, 4)), 0, roll(0.7f, 1.2f), size * 0.7f, size * 1.9f, 1.0f, 0.0f, {}, 0.34f }, Vector3(0.30f, 0.29f, 0.28f));
	}
	else if (isDust)
	{
		Real water = 0.0f, ground = 0.0f;
		if (TheTerrainLogic != nullptr && TheTerrainLogic->isUnderwater(at.X, at.Y, &water, &ground))
		{
			addPuff("exwater05", { nullptr, Vector3(at.X, at.Y, water + size * 0.3f), Vector3(0, 0, 14.0f + 12.0f * hard), 0, 0.7f, size * 0.7f, size * 2.0f, 0.0f, 50.0f, {}, 0.65f }, Vector3(0.80f, 0.86f, 0.90f));
			addPuff("excloud01", { nullptr, Vector3(at.X, at.Y, water + size * 0.2f), Vector3(0, 0, 4.0f), 0, 0.8f, size * 0.8f, size * 1.8f, 2.0f, 0.0f, {}, 0.30f }, Vector3(0.72f, 0.76f, 0.79f));
			return true;
		}
		RGBColor c = { 0.45f, 0.40f, 0.33f };
		if (TheTerrainVisual != nullptr)
			TheTerrainVisual->getTerrainColorAt(at.X, at.Y, &c);
		const Vector3 color(0.12f + c.red * 0.80f, 0.12f + c.green * 0.78f, 0.11f + c.blue * 0.76f); // dust is a little paler than the ground
		const int clouds = 2 + (int)std::min(size * 0.12f, 3.0f);
		for (int i = 0; i < clouds; ++i)
		{
			const float a = (i + roll(0, 1)) / clouds * 6.2832f, out = roll(0.5f, 1.0f) * (4.0f + size * 0.9f) * hard;
			addPuff("excloud01", { nullptr, at + Vector3(0, 0, size * 0.15f), Vector3(cosf(a) * out + moving.X * 0.12f, sinf(a) * out + moving.Y * 0.12f, roll(1.5f, 5.0f)), 0, roll(0.7f, 1.2f), size * 0.6f, size * roll(1.3f, 2.0f), 2.2f, 0.0f, {}, 0.42f * hard }, color);
		}
		if (size > 3.0f && hard > 0.5f)
			addPuff("exsmalldirtdebris", { nullptr, at + Vector3(0, 0, size * 0.2f), Vector3(moving.X * 0.15f, moving.Y * 0.15f, 18.0f * hard), 0, 0.6f, size * 0.5f, size * 1.4f, 0.0f, 60.0f, {}, 0.9f }, color * 0.7f);
	}
	else
	{
		addPuff("exspark02", { nullptr, at, Vector3(0, 0, 0), 0, 0.16f, size * 0.35f, size * 1.1f, 0.0f, 0.0f, {}, 0.0f }, Vector3(1.0f, 0.9f, 0.7f) * hard);
		addPuff("exlnzflar2", { nullptr, at, Vector3(0, 0, 0), 0, 0.12f, size * 0.9f, size * 1.3f, 0.0f, 0.0f, {}, 0.0f }, Vector3(0.8f, 0.7f, 0.5f) * hard);
	}
	return true;
}

/// For places that know nothing of W3D.
bool W3DEffects_play(const char *name, const float *pos, const float *speed, float size) { return W3DEffects::play(name, pos, speed, size); }

namespace
{
/// Finds out whether the puffs from this place in the list on are one cloud: many of them, born together. A trail or the smoke of a chimney is none.
void makeCloud(size_t first, float youngest, float oldest, uint32_t seed)
{
	const size_t number = s_sprites.size() - first;
	if (number < 4 || s_clouds.size() == FX::MAX_CLOUDS)
		return;
	Vector3 center(0, 0, 0);
	float sum = 0.0f, size = 0.0f, way = 0.0f;
	for (size_t i = first; i < s_sprites.size(); ++i)
	{
		const FX::Sprite &s = s_sprites[i];
		const float w = s.color[3] * s.size * s.size;
		center += Vector3(s.pos[0], s.pos[1], s.pos[2]) * w;
		size += s.size * w;
		sum += w;
	}
	if (sum <= 0.0f)
		return;
	center /= sum;
	size /= sum;
	for (size_t i = first; i < s_sprites.size(); ++i)
	{
		const FX::Sprite &s = s_sprites[i];
		way += (Vector3(s.pos[0], s.pos[1], s.pos[2]) - center).Length2() * s.color[3] * s.size * s.size;
	}
	const float width = size + 2.0f * sqrtf(way / sum), age = oldest / FRAMES_PER_SECOND;
	const float strength = std::min((number - 3) / 5.0f, 1.0f) * std::clamp(1.0f - (oldest - youngest - 12.0f) / 25.0f, 0.0f, 1.0f) * std::clamp((width - 10.0f) / 15.0f, 0.0f, 1.0f);
	if (strength <= 0.0f)
		return;
	s_clouds.push_back({ { center.X, center.Y, center.Z }, 1.0f / (width * 0.9f), strength, (float)(mix(seed) & 1023), 0.30f * (1.0f - expf(-1.2f * age)) + 0.05f * age, 1.0f / (width * 0.5f) });
	for (size_t i = first; i < s_sprites.size(); ++i)
		s_sprites[i].cloud = (float)s_clouds.size();
}

/// For tests (DEFINITIVE_EFFECTS_COMPARE): the effects of the original and the new ones by turns in the same scene, so that other programs slow down both alike.
bool isTurnOfOriginal()
{
	static const bool isComparing = getenv("DEFINITIVE_EFFECTS_COMPARE") != nullptr;
	if (!isComparing)
		return false;
	static std::vector<double> times[2]; // new, original
	static auto last = std::chrono::steady_clock::now();
	static int turn = 0, pictures = 0;
	static size_t most = 0;
	const auto now = std::chrono::steady_clock::now();
	const double ms = std::chrono::duration<double, std::milli>(now - last).count();
	last = now;
	most = std::max(most, s_sprites.size() + s_flat.size());
	if (++pictures > 5) // the first ones still belong to the turn before
		times[turn].push_back(ms);
	if (pictures == 45)
	{
		pictures = 0;
		turn ^= 1;
		if (turn == 0 && times[1].size() >= 240)
		{
			double median[2], slow[2], longest[2], middle[2] = { 0, 0 };
			for (int i = 0; i < 2; ++i)
			{
				std::sort(times[i].begin(), times[i].end());
				const size_t n = times[i].size();
				median[i] = times[i][n / 2];
				slow[i] = times[i][n - 1 - n / 100];
				longest[i] = times[i][n - 1];
				for (size_t k = n / 10; k < n - n / 10; ++k)
					middle[i] += times[i][k] / (n - n / 10 * 2);
				times[i].clear();
			}
			fprintf(stderr, "[Definitive] effects compared: original %.3f ms, new %.3f ms (medians), %.3f and %.3f ms (average without the slowest and fastest tenth), up to %u puffs, frame %u\n", median[1], median[0], middle[1], middle[0], (unsigned)most, TheGameLogic->getFrame());
			fprintf(stderr, "[Definitive] effects slowest: original %.3f ms, new %.3f ms (one percent), %.3f and %.3f ms (longest picture)\n", slow[1], slow[0], longest[1], longest[0]);
			most = 0;
		}
	}
	return turn == 1;
}
} // namespace

bool W3DEffects::begin(RenderInfoClass &rinfo)
{
	if (s_state == NOT_LOADED || (s_state == OFF && s_isNewDevice)) // a new device does not have the pictures of the one before
		load(DX8Wrapper::_Get_D3D_Device8());
	if (s_state != READY || isTurnOfOriginal())
		return false;
	s_flat.clear();
	s_sprites.clear();
	s_heat.clear();
	s_glows.clear();
	s_clouds.clear();
	const Matrix3D &camera = rinfo.Camera.Get_Transform();
	s_eye = camera.Get_Translation();
	s_forward = -camera.Get_Z_Vector();
	const UnsignedInt ticks = LOGICFRAMES_PER_SECOND / 30;
	s_phase = ((TheGameClient->getFrame() % ticks) + TheFramePacer->getLogicFramePhase()) / ticks;
	s_seconds = (TheGameClient->getFrame() + TheFramePacer->getLogicFramePhase()) / LOGICFRAMES_PER_SECOND;
	drawPuffs();
	return true;
}

int W3DEffects::add(ParticleSystem *system)
{
	const ParticleSystemInfo::ParticleShaderType shader = system->getShaderType();
	if (!system->isUsingParticles() || (shader != ParticleSystemInfo::ADDITIVE && shader != ParticleSystemInfo::ALPHA && shader != ParticleSystemInfo::ALPHA_TEST) ||
		system->getParticleAlignment() == ParticleSystemInfo::PARTICLE_ALIGNMENT_CONFORMING)
		return -1;
	const Look *look = findLook(system);
	if (look == nullptr)
		return -1;

	const bool additive = shader == ParticleSystemInfo::ADDITIVE, flat = system->getParticleAlignment() != ParticleSystemInfo::PARTICLE_ALIGNMENT_BILLBOARD;
	// Dust and smoke do not glow by themselves: at night they are as dark as the ground around them. Fire and sparks keep their brightness.
	const bool night = !additive && look->light <= 0.0f && TheGlobalData->m_timeOfDay == TIME_OF_DAY_NIGHT;
	const float shade[3] = { night ? 0.34f : 1.0f, night ? 0.38f : 1.0f, night ? 0.48f : 1.0f };
	Glow glow;
	int number = 0;
	const size_t first = s_sprites.size();
	float youngest = 1e9f, oldest = 0.0f;
	const Definitive::Graphics::RHI::GfxWind &wind = Definitive::Graphics::currentWind(); // the same for flags and trees
	for (Particle *p = system->getFirstParticle(); p; p = p->m_systemNext)
	{
		const Coord3D *pos = p->getPosition();
		const float size = p->getSize() * look->size, alpha = std::clamp(p->getAlpha(), 0.0f, 1.0f);
		const RGBColor *color = p->getColor();
		const float red = std::clamp(color->red, 0.0f, 1.0f), green = std::clamp(color->green, 0.0f, 1.0f), blue = std::clamp(color->blue, 0.0f, 1.0f);
		if (size <= 0.0f || (additive ? red + green + blue < 0.012f : alpha < 0.004f))
			continue;
		const uint32_t dice = mix(p->getPersonality() + 1);
		const FX::Material &material = s_materials[look->first + (dice & 0xff) % look->variants];
		const float age = p->getElapsedFrames() + s_phase, life = std::max((float)p->m_lifetime, 1.0f), grown = std::min(age / life, 1.0f);
		const float last = material.frames - 1.0f;

		FX::Sprite s;
		s.pos[0] = pos->x;
		s.pos[1] = pos->y;
		s.pos[2] = pos->z;
		if (look->wind > 0.0f)
		{
			const float t = age / FRAMES_PER_SECOND, away = look->wind * t * std::min(t, 2.0f) * 1.4f * windAt(wind, pos->x, pos->y);
			s.pos[0] += wind.direction[0] * away;
			s.pos[1] += wind.direction[1] * away;
		}
		s.size = size;
		const float strength = additive ? 1.0f : alpha;
		s.color[0] = red * strength * shade[0];
		s.color[1] = green * strength * shade[1];
		s.color[2] = blue * strength * shade[2];
		s.color[3] = additive ? 0.0f : alpha;
		const float angle = p->getAngle();
		s.spin[0] = cosf(angle);
		s.spin[1] = sinf(angle);
		s.kind = look->first + (dice & 0xff) % look->variants;
		if ((dice >> 8 & 1) && !(look->flags & LOOK_NO_MIRROR))
			s.kind |= FX::SPRITE_MIRROR;
		if (flat)
		{
			s.kind = (s.kind | FX::SPRITE_FLAT) ^ FX::SPRITE_MIRROR;
			s.spin[1] = -s.spin[1];
		}
		if (look->flags & LOOK_ONCE)
			s.frame = last * grown;
		else if (material.flags & FX::MATERIAL_LOOP)
			s.frame = part(dice >> 9) * material.frames + age / FRAMES_PER_SECOND * look->speed;
		else
		{
			const float span = std::min(life / FRAMES_PER_SECOND * look->speed, last);
			s.frame = part(dice >> 9) * (last - span) + span * grown;
		}
		s.stretch = 1.0f;
		// Only a narrow edge, so that everything that stands on the ground stays as large and as bright as before. Glows have no volume, their edge is still narrower.
		s.soft = flat ? 0.3f : std::clamp(size * look->soft * (additive && look->light <= 0.0f ? 0.12f : 0.45f), 0.3f, 8.0f);
		s.cloud = 0.0f;
		youngest = std::min(youngest, age);
		oldest = std::max(oldest, age);
		s.wear = std::clamp((grown - 0.6f) * 2.5f, 0.0f, 1.0f) * look->wear;
		(flat ? s_flat : s_sprites).push_back(s);
		++number;

		if (look->light > 0.0f)
		{
			const float w = (red + green + blue) * strength * size * size;
			glow.pos += Vector3(s.pos[0], s.pos[1], s.pos[2]) * w;
			glow.color += Vector3(red, green, blue) * (w / std::max(red + green + blue, 0.01f));
			glow.size += size * w;
			glow.weight += w;
		}
	}
	if (!additive && !flat && (s_materials[look->first].flags & FX::MATERIAL_LIT))
		makeCloud(first, youngest, oldest, (uint32_t)system->getSystemID());
	if (glow.weight > 0.0f)
	{
		glow.pos /= glow.weight;
		glow.color *= 3.0f / glow.weight;
		glow.size /= glow.weight;
		glow.weight = std::min(glow.weight / (glow.size * glow.size * 3.0f), 2.5f);
		glow.heat = look->heat * glow.weight;
		glow.weight *= look->light;
		s_glows.push_back(glow);
	}
	return number;
}

void W3DEffects::draw(RenderInfoClass &rinfo)
{
	if (s_state != READY)
		return;

	// From far to near.
	s_order.resize(s_sprites.size());
	for (uint32_t i = 0; i < s_order.size(); ++i)
		s_order[i] = { Vector3::Dot_Product(Vector3(s_sprites[i].pos[0], s_sprites[i].pos[1], s_sprites[i].pos[2]) - s_eye, s_forward), i };
	std::sort(s_order.begin(), s_order.end(), [](const Ordered &a, const Ordered &b) { return a.depth != b.depth ? a.depth > b.depth : a.index < b.index; });
	s_sorted.resize(s_sprites.size());
	for (uint32_t i = 0; i < s_order.size(); ++i)
		s_sorted[i] = s_sprites[s_order[i].index];

	// The strongest fires light their surroundings.
	std::sort(s_glows.begin(), s_glows.end(), [](const Glow &a, const Glow &b) { return a.weight * a.size > b.weight * b.size; });
	std::vector<FX::Light> lights;
	const bool isSimple = TheGameLODManager != nullptr && TheGameLODManager->getStaticLODLevel() == STATIC_GAME_LOD_LOW;
	const Look *const air = !isSimple && TheGlobalData->m_useHeatEffects ? lookNamed("excloud01") : nullptr;
	for (const Glow &g : s_glows)
	{
		if (isSimple || lights.size() == FX::MAX_LIGHTS)
			break;
		const float radius = std::clamp(g.size * 1.6f, 12.0f, 140.0f);
		SphereClass sphere(g.pos, radius);
		if (rinfo.Camera.Cull_Sphere(sphere))
			continue;
		const float away = std::max(Vector3::Dot_Product(g.pos - s_eye, s_forward), 1.0f);
		if (air != nullptr && g.heat > 0.05f && g.size / away > 0.02f && s_heat.size() < 24) // hot air above it
		{
			FX::Sprite s = {};
			s.pos[0] = g.pos.X;
			s.pos[1] = g.pos.Y;
			s.pos[2] = g.pos.Z + g.size * 0.6f;
			s.size = g.size * 1.7f;
			s.color[3] = std::min(g.heat, 1.0f);
			s.spin[0] = 1.0f;
			s.frame = fmodf(s_seconds * 22.0f + g.size * 7.0f, s_materials[air->first].frames - 1.0f);
			s.kind = air->first;
			s.stretch = 1.4f;
			s.soft = 6.0f;
			s_heat.push_back(s);
		}
		if (const Definitive::Graphics::RHI::GfxScene *scene = Definitive::Graphics::currentScene()) // an explosion whose own light is already there
			if (std::any_of(scene->lights, scene->lights + scene->numLights, [&](const auto &l) { return (Vector3(l.position[0], l.position[1], l.position[2]) - g.pos).Length() < l.farRadius * 0.5f; }))
				continue;
		const float flicker = 0.9f + 0.1f * sinf(s_seconds * 23.0f + g.size) * sinf(s_seconds * 13.7f);
		const float k = 0.30f * std::min(g.weight, 1.2f) * flicker;
		lights.push_back({ { g.pos.X, g.pos.Y, g.pos.Z }, radius, { g.color.X * k, g.color.Y * k * 0.72f, g.color.Z * k * 0.5f }, 0.0f });
	}

	// Many small fires at one place are as bright as one of them.
	std::vector<float> crowd(lights.size(), 0.0f);
	for (size_t i = 0; i < lights.size(); ++i)
		for (const FX::Light &other : lights)
		{
			const Vector3 way(other.pos[0] - lights[i].pos[0], other.pos[1] - lights[i].pos[1], other.pos[2] - lights[i].pos[2]);
			crowd[i] += std::max(1.0f - way.Length() / (0.5f * (other.radius + lights[i].radius)), 0.0f);
		}
	for (size_t i = 0; i < lights.size(); ++i)
		for (float &c : lights[i].color)
			c /= std::max(crowd[i], 1.0f);

	FX::Frame frame = {};
	const Matrix3D &camera = rinfo.Camera.Get_Transform();
	Matrix3D view;
	camera.Get_Orthogonal_Inverse(view);
	Matrix4x4 projection;
	rinfo.Camera.Get_D3D_Projection_Matrix(&projection);
	for (int r = 0; r < 4; ++r)
		for (int c = 0; c < 4; ++c)
		{
			frame.proj[r][c] = projection[r][c];
			if (r < 3)
				frame.view[r][c] = view[r][c];
		}
	frame.camera[0] = s_eye.X;
	frame.camera[1] = s_eye.Y;
	frame.camera[2] = s_eye.Z;
	frame.time = s_seconds;
	const GlobalData::TerrainLighting &sun = TheGlobalData->m_terrainObjectsLighting[TheGlobalData->m_timeOfDay][0];
	Vector3 toSun(-sun.lightPos.x, -sun.lightPos.y, -sun.lightPos.z);
	toSun.Normalize();
	float sunColor[3] = { sun.diffuse.red, sun.diffuse.green, sun.diffuse.blue }, ambient[3] = { sun.ambient.red, sun.ambient.green, sun.ambient.blue };
	if (const Definitive::Graphics::RHI::GfxScene *scene = Definitive::Graphics::currentScene()) // the same sun as for everything else
	{
		toSun.Set(scene->toSun[0], scene->toSun[1], scene->toSun[2]);
		std::copy_n(scene->sunColor, 3, sunColor);
		std::copy_n(scene->ambientColor, 3, ambient);
	}
	const auto tone = [](const float *c, float *out) // only the hue, the smoke of the original has the same brightness at any time of day
	{
		const float light = std::max(c[0] * 0.3f + c[1] * 0.59f + c[2] * 0.11f, 0.001f);
		for (int i = 0; i < 3; ++i)
			out[i] = 0.97f + 0.03f * c[i] / light;
	};
	frame.toSun[0] = toSun.X;
	frame.toSun[1] = toSun.Y;
	frame.toSun[2] = toSun.Z;
	tone(sunColor, frame.sunColor);
	tone(ambient, frame.ambient);
	frame.materials = s_materials.data();
	frame.materialCount = (uint32_t)s_materials.size();
	frame.lights = lights.data();
	frame.lightCount = (uint32_t)lights.size();
	frame.clouds = s_clouds.data();
	frame.cloudCount = (uint32_t)s_clouds.size();
	frame.flat = s_flat.data();
	frame.flatCount = (uint32_t)s_flat.size();
	frame.sprites = s_sorted.data();
	frame.spriteCount = (uint32_t)s_sorted.size();
	frame.heat = s_heat.data();
	frame.heatCount = (uint32_t)s_heat.size();
	if (!FX::draw(DX8Wrapper::_Get_D3D_Device8(), frame))
	{
		fprintf(stderr, "[Definitive] effects: %s\n", s_isNewDevice ? "loading again for the new graphics device" : "drawing failed, using the old pictures");
		s_state = OFF;
	}
}

void W3DEffects::reset()
{
	s_puffs.clear();
	s_lookOfTemplate.clear();
}

void W3DEffects::count(ParticleSystem *system, RenderInfoClass &rinfo)
{
	struct Seen { double area = 0.0; unsigned particles = 0, frames = 0, last = 0, systems = 0, lastID = 0; };
	static const char *const file = getenv("DEFINITIVE_EFFECTS_STATS");
	static std::map<std::string, Seen> all;
	static unsigned written = 0;
	if (file == nullptr || system->getTemplate() == nullptr)
		return;
	const unsigned frame = TheGameClient->getFrame();
	Seen &s = all[system->getTemplate()->getName().str()];
	if ((unsigned)system->getSystemID() > s.lastID)
	{
		s.lastID = (unsigned)system->getSystemID();
		++s.systems;
	}
	const bool additive = system->getShaderType() == ParticleSystemInfo::ADDITIVE;
	for (Particle *p = system->getFirstParticle(); p; p = p->m_systemNext)
	{
		const Coord3D *pos = p->getPosition();
		Vector3 screen;
		if (rinfo.Camera.Project(screen, Vector3(pos->x, pos->y, pos->z)) != CameraClass::INSIDE_FRUSTUM)
			continue;
		const Vector3 eye = rinfo.Camera.Get_Position() - Vector3(pos->x, pos->y, pos->z);
		const RGBColor *c = p->getColor();
		const float seen = additive ? (c->red + c->green + c->blue) / 3.0f : p->getAlpha();
		s.area += p->getSize() * p->getSize() / std::max(eye.Length2(), 1.0f) * seen;
		++s.particles;
		s.frames += s.last != frame;
		s.last = frame;
	}
	if (frame > written + 300)
	{
		written = frame;
		if (FILE *out = fopen(file, "w"))
		{
			fprintf(out, "frame %u\n", frame);
			for (const auto &e : all)
				if (e.second.particles)
					fprintf(out, "%s\t%.3f\t%u\t%u\t%u\n", e.first.c_str(), e.second.area, e.second.particles, e.second.frames, e.second.systems);
			fclose(out);
		}
	}
}
