/*
**	Definitive Edition: Trees and bushes with crown, branches and leaves, see W3DPlants.h.
**
**	The line in Options.ini:
**	  Trees = 0/1/2/3        like the original / few leaves / normal / all leaves also far away
**
**	Packs/Landscape.pack has Art/Trees/<model>@<texture>.tre for every kind and Art/Trees/leaves.dds with the pictures of leaves and bark.
*/

#include "Lib/BaseType.h"
#include "WWLib/always.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/GlobalData.h"
#include "Common/OptionPreferences.h"
#include "GraphicsDriver/GraphicsDriver.h"
#include "GraphicsDriver/Landscape.h"
#include "GraphicsDriver/SceneShared.h"
#include "W3DDevice/GameClient/BaseHeightMap.h"
#include "W3DDevice/GameClient/Module/W3DTreeDraw.h"
#include "W3DDevice/GameClient/W3DLandscape.h"
#include "W3DDevice/GameClient/W3DMapState.h"
#include "W3DDevice/GameClient/W3DPlants.h"
#include "W3DDevice/GameClient/W3DShroud.h"
#include "W3DDevice/GameClient/W3DTreeBuffer.h"
#include "WW3D2/camera.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/hlod.h"
#include "WW3D2/matinfo.h"
#include "WW3D2/mesh.h"
#include "WW3D2/Renderer.h"
#include "WW3D2/shader.h"
#include "WW3D2/shadowdepth.h"
#include "WWMath/matrix3d.h"
#include "WWMath/matrix4.h"

namespace Gfx = Definitive::Graphics;

namespace
{

struct Kind
{
	Real height = 1.0f, radius = 1.0f;
};

#pragma pack(push, 1)
struct FileHead // *.tre, little endian, see write() in Tools/Landscape/trees.py
{
	char magic[4];
	UnsignedInt version;
	float height, radius;
	float colors[3][3];
	float snow, through, free[2];
	UnsignedInt numVertices, numIndices, numLods;
	UnsignedInt lods[3][2];
};
#pragma pack(pop)

Int s_level = -1;
Int s_drawnLevel = -1;	// the old buffers are filled for this setting
Bool s_failed = FALSE;
Int s_pictures = -1;	// 0: not there, 1: the driver has them
const W3DTreeBuffer *s_buffer = nullptr;
std::map<std::string, Int> s_found;

struct ObjectPlant
{
	RenderObjClass *object = nullptr;
	Int plant = -1;
	Bool wanted[2] = { FALSE, FALSE };	// the scene wants it in the picture, in the mirror
};
std::unordered_map<Int, ObjectPlant> s_objects;	// by DrawableID
std::unordered_map<const RenderObjClass *, Int> s_objectIDs;
std::vector<Kind> s_kinds;	// for every number of the driver
std::vector<Gfx::RHI::GfxPlantInstance> s_instances;
std::vector<Gfx::RHI::GfxPlantGroup> s_groups;

UnsignedInt s_generation = 0;	// of the driver when it got the models

void loadAgain();

Gfx::RHI::ILandscape *driver()
{
	Gfx::RHI::ILandscape *to = Gfx::landscape(DX8Wrapper::_Get_D3D_Device8());
	if (to && to->generation() != s_generation)
	{
		s_generation = to->generation();
		loadAgain();
	}
	return to;
}

Bool readFile(const std::string &name, std::vector<UnsignedByte> &data)
{
	File *file = TheFileSystem->openFile(name.c_str(), File::READ | File::BINARY);
	if (!file)
		return FALSE;
	const Int size = file->size();
	data.resize(std::max(size, 0));
	const Bool ok = size > 0 && file->read(data.data(), size) == size;
	file->close();
	return ok;
}

/// Array of pictures with all levels
Bool readPictures(const std::string &name, std::vector<UnsignedByte> &file, UnsignedInt &size, UnsignedInt &count, size_t &bytes)
{
	if (!readFile(name, file) || file.size() < 148 || memcmp(file.data(), "DDS ", 4) != 0 || memcmp(&file[84], "DX10", 4) != 0)
		return FALSE;
	memcpy(&size, &file[12], 4);
	memcpy(&count, &file[140], 4);
	bytes = 0;
	for (UnsignedInt s = size; s > 0; s >>= 1)
		bytes += (size_t)((s + 3) / 4) * ((s + 3) / 4) * 16;
	return count > 0 && count <= 256 && file.size() - 148 >= bytes * count;
}

Bool havePictures()
{
	if (s_pictures < 0)
	{
		s_pictures = 0;
		std::vector<UnsignedByte> color, relief;
		UnsignedInt size = 0, count = 0, size2 = 0, count2 = 0;
		size_t bytes = 0, bytes2 = 0;
		Gfx::RHI::ILandscape *to = driver();
		if (to && readPictures("Art\\Trees\\leaves.dds", color, size, count, bytes) && readPictures("Art\\Trees\\leaves_nrm.dds", relief, size2, count2, bytes2) &&
			size == size2 && count == count2)
		{
			std::vector<Gfx::RHI::GfxGroundImage> images(count);
			for (UnsignedInt i = 0; i < count; ++i)
			{
				images[i].color = color.data() + 148 + bytes * i;
				images[i].relief = relief.data() + 148 + bytes * i;
			}
			s_pictures = to->setPlantImages(images.data(), count, size) ? 1 : 0;
		}
	}
	return s_pictures > 0;
}

Real hashOf(Real x, Real y)
{
	const Real v = sinf(x * 12.9898f + y * 78.233f) * 43758.5453f;
	return v - floorf(v);
}

/// Brightness of the fog of war at a place, soft between the cells like the picture of it
Real shroudAt(W3DShroud *shroud, Real x, Real y)
{
	if (!shroud || shroud->getCellWidth() <= 0.0f || shroud->getCellHeight() <= 0.0f)
		return 1.0f;
	const Real u = std::clamp(x / shroud->getCellWidth() - 0.5f, 0.0f, (Real)std::max(shroud->getNumShroudCellsX() - 1, 0));
	const Real v = std::clamp(y / shroud->getCellHeight() - 0.5f, 0.0f, (Real)std::max(shroud->getNumShroudCellsY() - 1, 0));
	const Int i = (Int)u, j = (Int)v, k = std::min(i + 1, shroud->getNumShroudCellsX() - 1), l = std::min(j + 1, shroud->getNumShroudCellsY() - 1);
	const Real fx = u - i, fy = v - j;
	const Real low = shroud->getShroudLevel(i, j) * (1.0f - fx) + shroud->getShroudLevel(k, j) * fx;
	const Real high = shroud->getShroudLevel(i, l) * (1.0f - fx) + shroud->getShroudLevel(k, l) * fx;
	return (low * (1.0f - fy) + high * fy) / 255.0f;
}

struct Entry
{
	Int group;	// kind * number of levels + level
	Real distance;
	Gfx::RHI::GfxPlantInstance instance;
};
std::vector<Entry> s_entries;

/// Sorts the entries into groups, the near ones first: what is behind them is not computed.
Bool fillGroups()
{
	std::sort(s_entries.begin(), s_entries.end(), [](const Entry &a, const Entry &b) { return a.group != b.group ? a.group < b.group : a.distance < b.distance; });
	s_instances.clear();
	s_groups.clear();
	for (const Entry &entry : s_entries)
	{
		const Int model = entry.group / (Int)Gfx::RHI::GfxPlantModel::kLods;
		const UnsignedInt lod = entry.group % Gfx::RHI::GfxPlantModel::kLods;
		if (s_groups.empty() || s_groups.back().model != model || s_groups.back().lod != lod)
		{
			Gfx::RHI::GfxPlantGroup group;
			group.model = model;
			group.lod = lod;
			group.first = (UnsignedInt)s_instances.size();
			s_groups.push_back(group);
		}
		++s_groups.back().count;
		s_instances.push_back(entry.instance);
	}
	return !s_instances.empty();
}

void setWind(Gfx::RHI::GfxPlantView &view)
{
	const Gfx::RHI::GfxWind &wind = Gfx::currentWind();
	view.wind[0] = wind.direction[0];
	view.wind[1] = wind.direction[1];
	view.wind[2] = wind.strength;
	view.wind[3] = wind.seconds;
}

} // namespace

/// Adds one plant if it can be seen. sun: null for the picture itself, otherwise only the shadow has to be seen
static void addEntry(Entry &entry, const CameraClass &camera, const Vector3 *sun, Real pixels, Int coarser, Int plant, const Vector3 &location, Real scale, Bool upright)
{
	const Kind &kind = s_kinds[plant];
	const Real tall = kind.height * scale, wide = kind.radius * scale;
	SphereClass bounds(location + Vector3(0.0f, 0.0f, tall * 0.5f), upright ? sqrtf(tall * tall * 0.25f + wide * wide) * 1.1f : tall + wide);
	if (sun)
	{
		const Real length = tall / std::max(sun->Z, 0.12f);
		bounds.Center -= *sun * (length * 0.5f);
		bounds.Radius += length * 0.5f;
	}
	if (camera.Cull_Sphere(bounds))
		return;
	entry.instance.phase = hashOf(location.X, location.Y);
	entry.instance.ground = location.Z;
	entry.instance.wind = upright ? 1.0f : 0.0f;
	entry.distance = std::max((location - camera.Get_Position()).Length(), 1.0f);
	const Real size = tall * pixels / entry.distance; // height in points of the picture
	entry.group = plant * (Int)Gfx::RHI::GfxPlantModel::kLods + std::min((size > 330.0f ? 0 : size > 95.0f ? 1 : 2) + coarser, 2);
	s_entries.push_back(entry);
}

/// Has access to the trees of the buffer.
class W3DPlantsAccess
{
public:
	/// sun: null for the picture itself, otherwise the direction to the sun, only trees whose shadow can be seen are taken then
	static void collect(const W3DTreeBuffer &buffer, const CameraClass &camera, const Vector3 *sun, Real pixels, Int coarser)
	{
		W3DShroud *shroud = TheTerrainRenderObject ? TheTerrainRenderObject->getShroud() : nullptr;
		for (Int i = 0; i < buffer.m_numTrees; ++i)
		{
			const TTree &tree = buffer.m_trees[i];
			if (tree.treeType < 0 || tree.treeType >= buffer.m_numTreeTypes)
				continue;
			const TTreeType &type = buffer.m_treeTypes[tree.treeType];
			if (!W3DPlants::replaces(type.m_plant) || type.m_data == nullptr)
				continue;
			Entry entry;
			Gfx::RHI::GfxPlantInstance &to = entry.instance;
			to.shade = shroudAt(shroud, tree.location.X, tree.location.Y);
			if (to.shade < 0.01f)
				continue; // everything is black there

			// turned, scaled and moved like in loadTreesInVertexAndIndexBuffers(); the offset is already in the new model
			const Real c = tree.cos * tree.scale, s = tree.sin * tree.scale, offset = type.m_offset.Z;
			float local[3][4] = { { c, -s, 0.0f, 0.0f }, { s, c, 0.0f, 0.0f }, { 0.0f, 0.0f, tree.scale, offset * (1.0f - tree.scale) } };
			if (tree.m_toppleState != TOPPLE_UPRIGHT)
			{
				for (Int row = 0; row < 3; ++row)
					for (Int col = 0; col < 4; ++col)
						to.rows[row][col] = tree.m_mtx[row][0] * local[0][col] + tree.m_mtx[row][1] * local[1][col] + tree.m_mtx[row][2] * local[2][col] + (col == 3 ? tree.m_mtx[row][3] : 0.0f);
			}
			else
			{
				if (tree.pushAside > 0.0f)
				{
					const Real push = tree.pushAside * type.m_data->m_maxOutwardMovement;
					local[0][2] += push * tree.pushAsideCos;
					local[1][2] += push * tree.pushAsideSin;
					local[0][3] -= offset * push * tree.pushAsideCos;
					local[1][3] -= offset * push * tree.pushAsideSin;
					to.shade *= 1.0f - type.m_data->m_darkening * tree.pushAside;
				}
				local[0][3] += tree.location.X;
				local[1][3] += tree.location.Y;
				local[2][3] += tree.location.Z;
				memcpy(to.rows, local, sizeof(local));
			}
			addEntry(entry, camera, sun, pixels, coarser, type.m_plant, tree.location, tree.scale, tree.m_toppleState == TOPPLE_UPRIGHT);
		}
	}

	static void collectObjects(const CameraClass &camera, const Vector3 *sun, Real pixels, Int coarser, Bool mirror)
	{
		W3DShroud *shroud = TheTerrainRenderObject ? TheTerrainRenderObject->getShroud() : nullptr;
		for (auto &known : s_objects)
		{
			ObjectPlant &object = known.second;
			if (sun ? !object.object->Is_Not_Hidden_At_All() : !object.wanted[mirror ? 1 : 0])
				continue;
			if (!sun)
				object.wanted[mirror ? 1 : 0] = FALSE;
			const Matrix3D &place = object.object->Get_Transform();
			const Vector3 location = place.Get_Translation();
			const Real scale = object.object->Get_ObjectScale();
			Entry entry;
			entry.instance.shade = shroudAt(shroud, location.X, location.Y);
			if (entry.instance.shade < 0.01f)
				continue;
			for (Int row = 0; row < 3; ++row)
				for (Int col = 0; col < 4; ++col)
					entry.instance.rows[row][col] = place[row][col] * (col < 3 ? scale : 1.0f);
			addEntry(entry, camera, sun, pixels, coarser, object.plant, location, scale, place[2][2] > 0.9f);
		}
	}
};

Int W3DPlants::getLevel()
{
	if (TheLandscapeTestLevel >= 0)
		return TheLandscapeTestLevel;
	if (s_level < 0)
	{
		OptionPreferences pref;
		OptionPreferences::const_iterator it = pref.find("Trees");
		s_level = it == pref.end() ? 3 : std::clamp(atoi(it->second.str()), 0, 3); // off until the new models have been judged in the game
	}
	return s_level;
}

void W3DPlants::optionsChanged()
{
	s_level = -1;
}

Bool W3DPlants::isActive()
{
	return !s_failed && getLevel() > 0 && !s_kinds.empty();
}

Bool W3DPlants::hasChanged()
{
	const Int level = isActive() ? 1 : 0;
	if (s_drawnLevel == level)
		return FALSE;
	s_drawnLevel = level;
	return TRUE;
}

void W3DPlants::setBuffer(const W3DTreeBuffer *buffer, Bool exists)
{
	if (exists)
		s_buffer = buffer;
	else if (s_buffer == buffer)
		s_buffer = nullptr;
}

Bool W3DPlants::addObject(DrawableID id, RenderObjClass *object)
{
	removeObject(id);
	if (!object)
		return FALSE;
	// the model is known by its name and the picture of its first part, like in trees.py
	const Bool lod = object->Class_ID() == RenderObjClass::CLASSID_HLOD;
	RenderObjClass *part = lod ? (static_cast<HLodClass *>(object)->Get_Lod_Model_Count(0) > 0 ? static_cast<HLodClass *>(object)->Peek_Lod_Model(0, 0) : nullptr) : object;
	if (!part || part->Class_ID() != RenderObjClass::CLASSID_MESH)
		return FALSE;
	AsciiString texture;
	if (MaterialInfoClass *material = static_cast<MeshClass *>(part)->Get_Material_Info())
	{
		if (material->Texture_Count() > 0 && material->Peek_Texture(0))
			texture = material->Peek_Texture(0)->Get_Texture_Name().str();
		REF_PTR_RELEASE(material);
	}
	std::string model = object->Get_Name();
	model.erase(std::min(model.find('.'), model.size()));
	const Int plant = texture.isEmpty() ? -1 : find(model.c_str(), texture);
	if (plant < 0)
		return FALSE;
	ObjectPlant &to = s_objects[(Int)id];
	to = ObjectPlant();
	to.object = object;
	to.plant = plant;
	s_objectIDs[object] = (Int)id;
	return TRUE;
}

void W3DPlants::removeObject(DrawableID id)
{
	const auto known = s_objects.find((Int)id);
	if (known != s_objects.end())
	{
		s_objectIDs.erase(known->second.object);
		s_objects.erase(known);
	}
}

Bool W3DPlants::hasObject(DrawableID id)
{
	return isActive() && s_objects.count((Int)id) > 0;
}

Bool W3DPlants::takeObject(const RenderObjClass *object, Bool mirror)
{
	if (s_objectIDs.empty() || !isActive())
		return FALSE;
	const auto known = s_objectIDs.find(object);
	if (known == s_objectIDs.end())
		return FALSE;
	s_objects[known->second].wanted[mirror ? 1 : 0] = TRUE;
	return TRUE;
}

namespace
{
Int load(const std::string &key);

/// The graphics card was lost and has no models any more. They get the same numbers as before, because the trees of the map know them by these.
void loadAgain()
{
	std::vector<std::string> keys(s_kinds.size());
	for (const auto &known : s_found)
		if (known.second >= 0)
			keys[known.second] = known.first;
	s_pictures = -1;
	for (size_t i = 0; i < keys.size() && !s_failed; ++i)
		s_failed = load(keys[i]) != (Int)i;	// the old trees come back then
}
} // namespace

Int W3DPlants::find(const AsciiString &model, const AsciiString &texture)
{
	std::string key = std::string(model.str()) + "@" + texture.str();
	const size_t dot = key.rfind('.');
	if (dot != std::string::npos)
		key.erase(dot);
	std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return (char)tolower(c); });
	const auto known = s_found.find(key);
	if (known != s_found.end())
		return known->second;
	driver();	// the numbers of the known ones first
	const Int number = load(key);
	s_found[key] = number;
	return number;
}

namespace
{
/// Hands the model over to the driver, returns its number there or -1.
Int load(const std::string &key)
{
	std::vector<UnsignedByte> file;
	Gfx::RHI::ILandscape *to = driver();
	if (!to || !havePictures() || !readFile("Art\\Trees\\" + key + ".tre", file) || file.size() < sizeof(FileHead))
		return -1;
	FileHead head;
	memcpy(&head, file.data(), sizeof(head));
	using Vertex = Gfx::RHI::GfxPlantVertex;
	if (memcmp(head.magic, "DTRE", 4) != 0 || head.version != 1 || head.numLods != 3 || head.numVertices > 1000000 || head.numIndices > 3000000 ||
		file.size() != sizeof(head) + (size_t)head.numVertices * sizeof(Vertex) + (size_t)head.numIndices * 4)
	{
		fprintf(stderr, "[Landscape] the model of the tree %s is damaged\n", key.c_str());
		return -1;
	}
	Gfx::RHI::GfxPlantModel plant;
	std::vector<Vertex> vertices(head.numVertices);
	std::vector<uint32_t> indices(head.numIndices);
	memcpy(vertices.data(), file.data() + sizeof(head), vertices.size() * sizeof(Vertex));
	memcpy(indices.data(), file.data() + sizeof(head) + vertices.size() * sizeof(Vertex), indices.size() * 4);
	for (const uint32_t index : indices)
		if (index >= head.numVertices)
			return -1;
	plant.vertices = vertices.data();
	plant.numVertices = head.numVertices;
	plant.indices = indices.data();
	plant.numIndices = head.numIndices;
	for (Int i = 0; i < 3; ++i)
	{
		plant.firstIndex[i] = head.lods[i][0];
		plant.countIndex[i] = head.lods[i][1];
	}
	plant.height = head.height;
	plant.radius = head.radius;
	memcpy(plant.colors, head.colors, sizeof(plant.colors));
	plant.snow = head.snow;
	plant.through = head.through;
	const Int added = to->addPlant(plant);
	if (added < 0)
		return -1;
	if ((size_t)added >= s_kinds.size())
		s_kinds.resize(added + 1);
	s_kinds[added].height = head.height;
	s_kinds[added].radius = head.radius;
	return added;
}
} // namespace

static Gfx::RHI::GfxPlantView s_drawnView;	// of the last picture, the instances and groups belong to it
static Bool s_drawn = FALSE;

Bool W3DPlants::markShadows(UnsignedInt bits)
{
	Gfx::RHI::ILandscape *to = s_drawn && isActive() ? driver() : nullptr;
	if (!to || s_instances.empty())
		return FALSE;
	s_drawn = FALSE;
	Gfx::RHI::GfxPlantView view = s_drawnView;
	view.shadowMarks = bits;
	std::vector<Gfx::RHI::GfxPlantInstance> instances = s_instances;
	std::vector<Gfx::RHI::GfxPlantGroup> groups = s_groups;
	const Real flat = sqrtf(view.toLight[0][0] * view.toLight[0][0] + view.toLight[0][1] * view.toLight[0][1]);
	for (Gfx::RHI::GfxPlantGroup &group : groups)
	{
		group.lod = Gfx::RHI::GfxPlantModel::kLods - 1;
		const Real length = std::max(s_kinds[group.model].height * 0.6f * flat / std::max(view.toLight[0][2], 0.5f * flat), 1.0f);
		for (UnsignedInt i = group.first; i < group.first + group.count; ++i)
		{
			const Real x = instances[i].rows[0][3], y = instances[i].rows[1][3], step = flat > 0.01f ? length / flat : 0.0f;
			instances[i].wind = std::clamp((W3DMapState::getGroundAt(x - view.toLight[0][0] * step, y - view.toLight[0][1] * step) - instances[i].ground) / length, -1.0f, 1.0f);
		}
	}
	return to->drawPlants(view, instances.data(), (UnsignedInt)instances.size(), groups.data(), (UnsignedInt)groups.size());
}

void W3DPlants::draw(const W3DTreeBuffer &buffer, const CameraClass &camera, Bool mirror)
{
	Gfx::RHI::ILandscape *to = isActive() ? driver() : nullptr;
	s_drawn = FALSE;
	if (!to)
		return;
	// The matrices are set later than the camera, they have to be in the driver before they are read.
	DX8Wrapper::Apply_Render_State_Changes();
	Matrix4x4 view4, project4, both;
	DX8Wrapper::_Get_DX8_Transform(D3DTS_VIEW, view4);
	DX8Wrapper::_Get_DX8_Transform(D3DTS_PROJECTION, project4);
	const float *v = (const float *)&view4, *p = (const float *)&project4;
	Gfx::RHI::GfxPlantView view;
	for (Int row = 0; row < 4; ++row)
		for (Int col = 0; col < 4; ++col)
			for (Int k = 0; k < 4; ++k)
				view.clip[row][col] += v[col * 4 + k] * p[k * 4 + row]; // Direct3D 8 multiplies vectors from the left
	const Vector3 eye = camera.Get_Position();
	view.eye[0] = eye.X;
	view.eye[1] = eye.Y;
	view.eye[2] = eye.Z;

	Int width = 0, height = 0, bits = 0;
	bool windowed = false;
	WW3D::Get_Render_Target_Resolution(width, height, bits, windowed);
	const Int level = getLevel();
	const Real detail = level >= 3 ? 1.0f : level == 2 ? 0.65f : 0.35f;
	s_entries.clear();
	const Real pixels = fabsf(p[5]) * height * 0.5f * detail;
	W3DPlantsAccess::collect(buffer, camera, nullptr, pixels, mirror || level <= 1 ? 1 : 0);
	W3DPlantsAccess::collectObjects(camera, nullptr, pixels, mirror || level <= 1 ? 1 : 0, mirror);
	if (!fillGroups())
		return;

	const GlobalData::TerrainLighting *lights = TheGlobalData->m_terrainObjectsLighting[TheGlobalData->m_timeOfDay];
	view.ambient[0] = lights[0].ambient.red;
	view.ambient[1] = lights[0].ambient.green;
	view.ambient[2] = lights[0].ambient.blue;
	view.lights = std::min<Int>(MAX_GLOBAL_LIGHTS, 4);
	for (UnsignedInt i = 0; i < view.lights; ++i)
	{
		const Coord3D &d = lights[i].lightPos;
		const Real length = std::max(sqrtf(d.x * d.x + d.y * d.y + d.z * d.z), 1.0e-6f);
		view.toLight[i][0] = -d.x / length;
		view.toLight[i][1] = -d.y / length;
		view.toLight[i][2] = -d.z / length;
		view.color[i][0] = lights[i].diffuse.red;
		view.color[i][1] = lights[i].diffuse.green;
		view.color[i][2] = lights[i].diffuse.blue;
	}
	setWind(view);
	view.sceneLight = !mirror && Gfx::currentScene() != nullptr;
	view.relief = level >= 2 && !mirror;
	s_drawnView = view;
	s_drawn = !mirror;
	static Bool told = FALSE;
	if (!told)
	{
		told = TRUE;
		fprintf(stderr, "[Landscape] new trees of level %d, %d in the first picture\n", level, (Int)s_instances.size());
	}
	if (!to->drawPlants(view, s_instances.data(), (UnsignedInt)s_instances.size(), s_groups.data(), (UnsignedInt)s_groups.size()))
	{
		s_failed = TRUE; // the old trees come back with the next picture
		fprintf(stderr, "[Landscape] the new trees cannot be drawn\n");
	}
}

void W3DPlants::collectOldTrees(ShadowDepthClass &depth)
{
	if (s_buffer && TheGlobalData->isShadowsForProps())
		s_buffer->collectCasters(depth);
}

void W3DPlants::drawShadows(const CameraClass &camera, const Vector3 &toSun, const float toShadow[3][4])
{
	Gfx::RHI::ILandscape *to = s_buffer && isActive() && TheGlobalData->isShadowsForProps() ? driver() : nullptr;
	if (!to)
		return;
	s_entries.clear();
	// Seen from the sun all trees have the same size: middle level near by, simple ones if the whole map is seen.
	W3DPlantsAccess::collect(*s_buffer, camera, &toSun, getLevel() >= 3 ? 1400.0f : 700.0f, 1);
	W3DPlantsAccess::collectObjects(camera, &toSun, getLevel() >= 3 ? 1400.0f : 700.0f, 1, FALSE);
	if (!fillGroups())
		return;
	Gfx::RHI::GfxPlantView view;
	view.shadowMap = true;
	for (Int col = 0; col < 4; ++col)
	{
		view.clip[0][col] = 2.0f * toShadow[0][col] - (col == 3 ? 1.0f : 0.0f);
		view.clip[1][col] = -2.0f * toShadow[1][col] + (col == 3 ? 1.0f : 0.0f);
		view.clip[2][col] = toShadow[2][col];
	}
	view.clip[3][3] = 1.0f;
	setWind(view);
	to->drawPlants(view, s_instances.data(), (UnsignedInt)s_instances.size(), s_groups.data(), (UnsignedInt)s_groups.size());
}
