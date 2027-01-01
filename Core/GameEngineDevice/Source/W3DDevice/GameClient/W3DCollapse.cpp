/*
**	Definitive Edition: buildings that fall down, for the picture.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

#include "W3DDevice/GameClient/W3DCollapse.h"

#include "Common/GameUtility.h"
#include "Common/GlobalData.h"
#include "Common/LanSelfTest.h"
#include "Common/Player.h"
#include "Common/ThingTemplate.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "W3DDevice/GameClient/Module/W3DModelDraw.h"
#include "W3DDevice/GameClient/W3DDisplay.h"
#include "W3DDevice/GameClient/W3DPieceCloud.h"
#include "W3DDevice/GameClient/W3DScene.h"
#include "WW3D2/assetmgr.h"
#include "WW3D2/composite.h"
#include "WW3D2/dx8renderer.h"
#include "WW3D2/hlod.h"
#include "WW3D2/mesh.h"
#include "WW3D2/meshlevels.h"
#include "WW3D2/meshmdl.h"
#include "WW3D2/shadowdepth.h"
#include "WW3D2/texture.h"
#include "WW3D2/vertmaterial.h"
#include "WWMath/quat.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

using namespace Definitive::Physics;

namespace
{
/// New models say what a mesh is made of, see kitgame.md. Most say nothing, then it is stone.
Material stuffOf(const char *text)
{
	const char *word = text != nullptr ? strstr(text, "stuff=") : nullptr;
	if (word != nullptr)
		for (const auto &[name, material] : { std::pair("metal", Material::Metal), std::pair("wood", Material::Wood), std::pair("cloth", Material::Cloth) })
			if (strncmp(word + 6, name, strlen(name)) == 0)
				return material;
	return Material::Stone;
}

constexpr double LONGEST_WAIT = 1.0;				// seconds until the pieces have to be computed, otherwise the building disappears as before
constexpr double PREPARE_MS = 0.7;					// time for making models in one picture while nobody waits for them
constexpr double HURRY_MS = 1.0;						// and if a building is falling already
constexpr Int MOST_FALLS = 12;
constexpr double CLOUD = 1.5;						// so long the dust of the explosion hides the place
constexpr Real SMALLEST = 5.0f;							// lower things than this do not break into pieces
constexpr Int MOST_VERTICES = 250000;				// so many vertices of broken models are kept for the next building of this kind
constexpr Int MOST_TRIANGLES = 40000;				// bigger buildings break in a coarser version if they have one
const char *const BROKEN_TEXTURE = "trayconcrete01_d.tga";	// for surfaces that only appear when the building breaks

inline Vec toVec(const Vector3 &v) { return { v.X, v.Y, v.Z }; }

// Numbers for the picture only, the match has its own.
struct Dice
{
	UnsignedInt state;
	Real operator()(Real low, Real high)
	{
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		return low + (high - low) * static_cast<Real>(state & 0xffffff) / 16777216.0f;
	}
};

Bool contains(const char *name, const char *part)
{
	for (; name != nullptr && *name != 0; ++name)
		if (_strnicmp(name, part, strlen(part)) == 0)
			return TRUE;
	return FALSE;
}

/// All meshes of a model that can be seen now.
void collectMeshes(RenderObjClass *model, std::vector<MeshClass *> &meshes)
{
	if (model == nullptr || model->Is_Hidden() || model->Is_Animation_Hidden())
		return;
	if (model->Class_ID() == RenderObjClass::CLASSID_MESH)
	{
		MeshClass *mesh = static_cast<MeshClass *>(model);
		MeshModelClass *data = mesh->Peek_Model();
		if (data == nullptr || data->Get_Polygon_Count() == 0 || (data->Get_Flag(MeshGeometryClass::SKIN) && !data->Cloth))
			return;
		// light is no part of a building
		if (contains(mesh->Get_Name(), "NSGLOW") || contains(mesh->Get_Name(), "LIGHTBEAM") || contains(mesh->Get_Name(), "HEADLIGHT") || contains(mesh->Get_Name(), "MUZZLE"))
			return;
		const auto blend = data->Get_Shader(0).Get_Dst_Blend_Func();
		if (blend != ShaderClass::DSTBLEND_ZERO && blend != ShaderClass::DSTBLEND_ONE_MINUS_SRC_ALPHA) // light or painted shadow
			return;
		meshes.push_back(mesh);
	}
	else if (model->Class_ID() == RenderObjClass::CLASSID_HLOD)
	{
		HLodClass *lod = static_cast<HLodClass *>(model);
		const Int best = lod->Get_Lod_Count() - 1;
		for (Int i = 0; best >= 0 && i < lod->Get_Lod_Model_Count(best); ++i)
			collectMeshes(lod->Peek_Lod_Model(best, i), meshes);
	}
}

/// The models a drawable is made of, as they were drawn last. Most buildings have one, some have several draw modules.
void collectModels(Drawable *draw, std::vector<RenderObjClass *> &models)
{
	for (DrawModule **module = draw->getDrawModulesNonDirty(); module != nullptr && *module != nullptr; ++module)
		if (W3DModelDraw *look = dynamic_cast<W3DModelDraw *>(*module))
			if (look->getRenderObject() != nullptr)
				models.push_back(look->getRenderObject());
}

std::string nameOf(const std::vector<RenderObjClass *> &models)
{
	std::string name;
	for (RenderObjClass *model : models)
	{
		if (!name.empty())
			name += '+';
		name += model->Get_Name() != nullptr ? model->Get_Name() : "";
	}
	for (char &c : name)
		c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return name;
}

/// Several meshes that move together.
class RubbleClass : public CompositeRenderObjClass
{
public:
	explicit RubbleClass(const std::vector<MeshModelClass *> &models)
	{
		for (MeshModelClass *model : models)
		{
			MeshClass *mesh = MeshClass::Create_From_Model(model);
			mesh->Set_Container(this);
			m_meshes.push_back(mesh);
		}
		RubbleClass::Update_Obj_Space_Bounding_Volumes();
	}
	RubbleClass(const RubbleClass &that) : CompositeRenderObjClass(that)
	{
		for (MeshClass *mesh : that.m_meshes)
		{
			MeshClass *copy = static_cast<MeshClass *>(mesh->Clone());
			copy->Set_Container(this);
			m_meshes.push_back(copy);
		}
		RubbleClass::Update_Obj_Space_Bounding_Volumes();
	}
	virtual ~RubbleClass() override
	{
		for (MeshClass *mesh : m_meshes)
		{
			mesh->Set_Container(nullptr);
			mesh->Release_Ref();
		}
	}

	virtual RenderObjClass *Clone() const override { return NEW_REF(RubbleClass, (*this)); }
	virtual int Class_ID() const override { return CLASSID_UNKNOWN; }
	virtual int Get_Num_Sub_Objects() const override { return static_cast<int>(m_meshes.size()); }
	virtual RenderObjClass *Get_Sub_Object(int index) const override
	{
		m_meshes[index]->Add_Ref();
		return m_meshes[index];
	}
	virtual void Set_Transform(const Matrix3D &m) override
	{
		CompositeRenderObjClass::Set_Transform(m);
		for (MeshClass *mesh : m_meshes)
			mesh->Set_Transform(m);
	}
	virtual void Set_Position(const Vector3 &v) override
	{
		CompositeRenderObjClass::Set_Position(v);
		for (MeshClass *mesh : m_meshes)
			mesh->Set_Position(v);
	}
	virtual void Render(RenderInfoClass &rinfo) override
	{
		if (!Is_Not_Hidden_At_All())
			return;
		for (MeshClass *mesh : m_meshes)
			mesh->Render(rinfo);
	}
	virtual void Special_Render(SpecialRenderInfoClass &rinfo) override
	{
		if (Is_Not_Hidden_At_All())
			for (MeshClass *mesh : m_meshes)
				mesh->Special_Render(rinfo);
	}

private:
	std::vector<MeshClass *> m_meshes;
};

}

//-------------------------------------------------------------------------------------------------
/// The surface of some triangles of a mesh: textures, shaders and materials are those of one of them.
struct W3DCollapse::Look
{
	MeshModelClass *from = nullptr;		///< holds a reference
	Int polygon = 0;
	Int first = -1, second = -1;			///< numbers of the texture coordinates that BreakVertex has as u v and u2 v2
	Bool coloured = FALSE;
};

struct W3DCollapse::Job
{
	struct Source
	{
		std::vector<Vector3> positions, normals;
		std::vector<Vector2> first, second;
		std::vector<unsigned> colours;
		std::vector<TriIndex> triangles;
		std::vector<Int> lookOf;				///< one for all, or one for each triangle
		Matrix3D place;
		Material stuff = Material::Stone;
	};
	std::vector<Source> sources;
	std::vector<Bool> thin;						///< for each look: one can see through it, a fence or a net
	BreakSettings settings;
	std::vector<Chunk> chunks;
	std::atomic<bool> done { false };

	void run()
	{
		std::vector<BreakPart> parts;
		for (Source &source : sources)
		{
			// one part for each look, with the vertices it needs
			std::unordered_map<Int, std::size_t> partOf;
			std::vector<Int> local;
			for (std::size_t t = 0; t < source.triangles.size(); ++t)
			{
				const Int look = source.lookOf.size() == 1 ? source.lookOf[0] : source.lookOf[t];
				if (look >= 0)
					partOf.emplace(look, 0);
			}
			for (auto &entry : partOf)
			{
				BreakPart part;
				part.look = entry.first;
				part.stuff = source.stuff;
				part.thin = thin[entry.first];
				local.assign(source.positions.size(), -1);
				for (std::size_t t = 0; t < source.triangles.size(); ++t)
				{
					if ((source.lookOf.size() == 1 ? source.lookOf[0] : source.lookOf[t]) != entry.first)
						continue;
					for (Int k = 0; k < 3; ++k)
					{
						const std::size_t v = source.triangles[t][k];
						if (local[v] < 0)
						{
							local[v] = static_cast<Int>(part.vertices.size());
							BreakVertex vertex;
							Vector3 point;
							Matrix3D::Transform_Vector(source.place, source.positions[v], &point);
							vertex.position = toVec(point);
							Vector3 normal = source.place.Rotate_Vector(source.normals[v]);
							normal.Normalize();
							vertex.normal = toVec(normal);
							if (!source.first.empty())
								vertex.u = source.first[v].X, vertex.v = source.first[v].Y;
							if (!source.second.empty())
								vertex.u2 = source.second[v].X, vertex.v2 = source.second[v].Y;
							if (!source.colours.empty())
								vertex.colour = source.colours[v];
							part.vertices.push_back(vertex);
						}
						part.indices.push_back(static_cast<std::uint32_t>(local[v]));
					}
				}
				parts.push_back(std::move(part));
			}
		}
		sources.clear();
		std::sort(parts.begin(), parts.end(), [](const BreakPart &a, const BreakPart &b) { return a.look < b.look; }); // the same pieces every time
		chunks = breakUp(parts, settings);
		done.store(true, std::memory_order_release);
	}
};

class W3DCollapse::Worker
{
public:
	Worker() : m_thread([this] { loop(); }) {}
	~Worker()
	{
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_end = true;
			m_jobs.clear();
		}
		m_wake.notify_all();
		m_thread.join();
	}
	void add(std::shared_ptr<Job> job)
	{
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_jobs.push_back(std::move(job));
		}
		m_wake.notify_all();
	}
	void forget()
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_jobs.clear();
	}

private:
	void loop()
	{
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
		for (;;)
		{
			std::shared_ptr<Job> job;
			{
				std::unique_lock<std::mutex> lock(m_mutex);
				m_wake.wait(lock, [this] { return m_end || !m_jobs.empty(); });
				if (m_end)
					return;
				job = std::move(m_jobs.front());
				m_jobs.pop_front();
			}
			job->run();
		}
	}

	std::mutex m_mutex;
	std::condition_variable m_wake;
	std::deque<std::shared_ptr<Job>> m_jobs;
	bool m_end = false;
	std::thread m_thread; // the last one, it uses the others
};

struct W3DCollapse::Piece
{
	std::vector<MeshModelClass *> models;
	ShapeId shape = 0;
	Vec centre;
	Real radius = 1.0f, height = 0.0f;
	Material material = Material::Stone;
};

/// The pieces of one model.
struct W3DCollapse::Broken
{
	std::vector<Look> looks;
	std::shared_ptr<Job> job;
	std::vector<Piece> pieces;
	Real top = 1.0f, reach = 1.0f;		///< height and half width
	Bool ready = FALSE;
	Bool useless = FALSE;							///< nothing to break
	double used = 0.0;
	UnsignedInt group = 0;							///< of the buffers
	struct Room { Int vertices = 0, indices = 0; } rooms[4];	///< by the kind of vertices

	Room &roomOf(const ChunkPart &part)
	{
		const Look *look = part.look == LOOK_BROKEN ? nullptr : &looks[part.look];
		return rooms[(look != nullptr && look->second >= 0 ? 1 : 0) + (look != nullptr && look->coloured ? 2 : 0)];
	}

	Int vertices() const { return rooms[0].vertices + rooms[1].vertices + rooms[2].vertices + rooms[3].vertices; }

	~Broken()
	{
		for (Look &look : looks)
			REF_PTR_RELEASE(look.from);
		for (Piece &piece : pieces)
			for (MeshModelClass *&model : piece.models)
				REF_PTR_RELEASE(model);
	}
};

/// A building that falls now.
struct W3DCollapse::Fall
{
	Broken *what = nullptr;
	Matrix3D place;
	DrawableID drawable = INVALID_DRAWABLE_ID;
	std::string name;											///< of the model it had
	double begin = -1.0;									///< time of the match
	Bool sure = FALSE;										///< false: only if the model of the building is another one afterwards
	Bool blown = FALSE;										///< blown up, not only fallen down
	Bool started = FALSE;
	std::vector<RenderObjClass *> standIns;	///< the old look until the pieces are ready
	struct Waiting
	{
		RenderObjClass *model;
		W3DPieceCloud::Entry *entry;
		Int piece;
		double when;
	};
	std::vector<Waiting> waiting;					///< still at their places
	Dice dice { 1 };

	~Fall()
	{
		for (RenderObjClass *&model : standIns)
			remove(model);
		for (Waiting &wait : waiting)
		{
			if (TheW3DPieceCloud != nullptr)
				TheW3DPieceCloud->remove(wait.entry);
			remove(wait.model);
		}
	}
	static void remove(RenderObjClass *&model)
	{
		if (model != nullptr && model->Peek_Scene() != nullptr)
			model->Remove();
		REF_PTR_RELEASE(model);
	}
};

//-------------------------------------------------------------------------------------------------
W3DCollapse::W3DCollapse() {}

W3DCollapse::~W3DCollapse()
{
	m_worker.reset();
	reset();
	REF_PTR_RELEASE(m_stone);
}

void W3DCollapse::reset()
{
	if (m_worker)
		m_worker->forget();
	m_falls.clear();
	m_known.clear();
	m_damaged.clear();
	m_fallen = 0;
}

//-------------------------------------------------------------------------------------------------
W3DCollapse::Broken *W3DCollapse::brokenOf(Drawable *draw)
{
	std::vector<RenderObjClass *> models;
	collectModels(draw, models);
	if (models.empty())
		return nullptr;
	const std::string name = nameOf(models);
	const auto found = m_known.find(name);
	if (found != m_known.end())
		return found->second.get();

	Broken *broken = (m_known[name] = std::make_unique<Broken>()).get();
	auto job = std::make_shared<Job>();
	std::vector<MeshClass *> meshes;
	for (RenderObjClass *model : models)
		collectMeshes(model, meshes);

	// The finest version that is small enough. (see meshlevels.h)
	Int level = 0;
	for (;; ++level)
	{
		Int triangles = 0;
		Bool coarser = FALSE;
		for (MeshClass *mesh : meshes)
		{
			const MeshModelClass *data = mesh->Peek_Model();
			const Int levels = data->Levels ? static_cast<Int>(data->Levels->Levels.size()) : 0;
			triangles += level > 0 && levels > 0 ? data->Levels->Levels[std::min(level, levels) - 1].Count : data->Get_Polygon_Count();
			coarser = coarser || levels > level;
		}
		if (triangles <= MOST_TRIANGLES || !coarser)
			break;
	}

	Matrix3D inverse;
	models[0]->Get_Transform().Get_Orthogonal_Inverse(inverse); // without the scale of the drawable, there is none for buildings
	for (MeshClass *mesh : meshes)
	{
		MeshModelClass *data = mesh->Peek_Model();
		Job::Source source;
		const Int vertices = data->Get_Vertex_Count(), levels = data->Levels ? static_cast<Int>(data->Levels->Levels.size()) : 0;
		const MeshLevelsStruct::LevelStruct *coarse = level > 0 && levels > 0 ? &data->Levels->Levels[std::min(level, levels) - 1] : nullptr;
		const Int polygons = coarse != nullptr ? coarse->Count : data->Get_Polygon_Count();
		if (polygons == 0)
			continue;
		Matrix3D::Multiply(inverse, mesh->Get_Transform(), &source.place);
		if (data->Get_Flag(MeshGeometryClass::SKIN)) // flags and tarpaulins, as they hang now
		{
			source.positions.resize(vertices);
			source.normals.resize(vertices);
			mesh->Get_Deformed_Vertices(source.positions.data(), source.normals.data());
			source.place = inverse;
		}
		else
		{
			source.positions.assign(data->Get_Vertex_Array(), data->Get_Vertex_Array() + vertices);
			source.normals.assign(data->Get_Vertex_Normal_Array(), data->Get_Vertex_Normal_Array() + vertices);
		}
		std::vector<Int> like; // which triangle of the full mesh
		if (coarse != nullptr)
		{
			source.triangles.reserve(polygons);
			like.reserve(polygons);
			for (Int t = 0; t < polygons; ++t)
			{
				uint32 triangle[4];
				coarse->Get_Triangle(t, triangle);
				source.triangles.push_back(TriIndex(static_cast<UnsignedShort>(triangle[0]), static_cast<UnsignedShort>(triangle[1]), static_cast<UnsignedShort>(triangle[2])));
				like.push_back(static_cast<Int>(triangle[3]));
			}
		}
		else
			source.triangles.assign(data->Get_Polygon_Array(), data->Get_Polygon_Array() + polygons);
		source.stuff = data->Cloth || data->Wave ? Material::Cloth : stuffOf(data->Get_User_Text());

		Look look;
		look.from = data;
		for (Int pass = 0; pass < data->Get_Pass_Count(); ++pass)
			for (Int stage = 0; stage < MeshMatDescClass::MAX_TEX_STAGES; ++stage)
			{
				const Vector2 *uv = data->Get_UV_Array(pass, stage);
				if (uv == nullptr)
					continue;
				Int index = 0;
				while (index < data->Get_UV_Array_Count() && data->Get_UV_Array_By_Index(index) != uv)
					++index;
				if (look.first < 0 || look.first == index)
				{
					if (look.first < 0)
						source.first.assign(uv, uv + vertices);
					look.first = index;
				}
				else if (look.second < 0 && !data->Cloth)
				{
					source.second.assign(uv, uv + vertices);
					look.second = index;
				}
			}
		data->Release_UV_Copies();
		if (const unsigned *colours = data->Get_Color_Array(0, false))
		{
			source.colours.assign(colours, colours + vertices);
			look.coloured = TRUE;
		}

		// The same textures, shaders and materials: one look.
		const Bool several = data->Has_Texture_Array(0, 0) || data->Has_Shader_Array(0) || data->Has_Material_Array(0);
		std::vector<std::pair<std::pair<const void *, std::pair<const void *, UnsignedInt>>, Int>> known;
		for (Int t = 0; t < (several ? polygons : 1); ++t)
		{
			const Int i = coarse != nullptr ? like[t] : t;
			const auto key = std::make_pair(static_cast<const void *>(data->Peek_Texture(i)), std::make_pair(static_cast<const void *>(data->Peek_Material(data->Get_Polygon_Array()[i].I)), data->Get_Shader(i).Get_Bits()));
			Int number = -1;
			for (const auto &entry : known)
				if (entry.first == key)
					number = entry.second;
			if (number < 0)
			{
				number = static_cast<Int>(broken->looks.size());
				known.push_back({ key, number });
				look.polygon = i;
				look.from->Add_Ref();
				broken->looks.push_back(look);
				const ShaderClass shader = data->Get_Shader(i);
				job->thin.push_back(shader.Get_Alpha_Test() != ShaderClass::ALPHATEST_DISABLE || shader.Get_Dst_Blend_Func() != ShaderClass::DSTBLEND_ZERO);
			}
			source.lookOf.push_back(number);
		}
		job->sources.push_back(std::move(source));
	}

	if (job->sources.empty())
	{
		broken->useless = TRUE;
		return broken;
	}
	job->settings.fewest = 12;
	job->settings.most = 120;
	broken->job = job;
	if (!m_worker)
		m_worker = std::make_unique<Worker>();
	m_worker->add(job);
	return broken;
}

//-------------------------------------------------------------------------------------------------
namespace
{

/// Buildings that can break: not bridges, walls to walk on, mines, things under construction.
Bool canBreak(const Drawable *draw)
{
	const Object *object = draw->getObject();
	return object != nullptr && object->isKindOf(KINDOF_STRUCTURE) && !object->isKindOf(KINDOF_BRIDGE) && !object->isKindOf(KINDOF_BRIDGE_TOWER)
		&& !object->isKindOf(KINDOF_LANDMARK_BRIDGE) && !object->isKindOf(KINDOF_WALK_ON_TOP_OF_WALL) && !object->isKindOf(KINDOF_MINE)
		&& !object->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION) && object->getTemplate()->getTemplateGeometryInfo().getMaxHeightAbovePosition() >= SMALLEST
		&& !TheGameLogic->isLoadingMap();
}

}

void W3DCollapse::prepare(Drawable *draw)
{
	if (canBreak(draw))
		m_damaged.push_back(draw->getID());
}

W3DCollapse::Fall *W3DCollapse::begin(Drawable *draw)
{
	if (!canBreak(draw) || m_falls.size() >= MOST_FALLS || !isSeen(*draw->getPosition(), 80.0f))
		return nullptr;
	Broken *broken = brokenOf(draw);
	if (broken == nullptr || broken->useless)
		return nullptr;

	std::vector<RenderObjClass *> models;
	collectModels(draw, models);
	auto fall = std::make_unique<Fall>();
	fall->what = broken;
	fall->place = models[0]->Get_Transform();
	fall->drawable = draw->getID();
	fall->name = nameOf(models);
	fall->dice.state = 0x9e3779b9u * (static_cast<UnsignedInt>(draw->getID()) + 1) | 1u;
	if (!broken->ready)
		for (RenderObjClass *model : models) // until the pieces are there
			if (RenderObjClass *copy = model->Clone())
			{
				copy->Set_Transform(model->Get_Transform());
				copy->Set_User_Data(nullptr);
				fall->standIns.push_back(copy);
			}
	m_falls.push_back(std::move(fall));
	return m_falls.back().get();
}

void W3DCollapse::destroyed(Drawable *draw)
{
	begin(draw);
}

Bool W3DCollapse::sinks(Drawable *draw)
{
	Fall *fall = begin(draw);
	if (fall == nullptr)
		return FALSE;
	fall->sure = TRUE;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/// Models and shape of one piece.
void W3DCollapse::make(Broken &broken, Piece &piece, PhysicsWorld &world)
{
	const Chunk &chunk = broken.job->chunks[&piece - broken.pieces.data()];
	piece.centre = chunk.centre;
	piece.radius = chunk.radius;
	piece.height = chunk.centre.z;
	piece.material = chunk.stuff;
	std::vector<Vector3> positions, normals;
	std::vector<Vector2> first, second;
	std::vector<unsigned> colours;
	std::vector<TriIndex> triangles;
	for (const ChunkPart &part : chunk.parts)
	{
		const Bool inside = part.look == LOOK_BROKEN;
		const Look &look = broken.looks[inside ? 0 : part.look];
		const std::size_t count = part.vertices.size();
		positions.resize(count);
		normals.resize(count);
		first.resize(count);
		second.resize(count);
		colours.resize(count);
		for (std::size_t i = 0; i < count; ++i)
		{
			const BreakVertex &v = part.vertices[i];
			positions[i].Set(v.position.x, v.position.y, v.position.z);
			normals[i].Set(v.normal.x, v.normal.y, v.normal.z);
			first[i].Set(v.u, v.v);
			second[i].Set(v.u2, v.v2);
			colours[i] = v.colour;
		}
		triangles.resize(part.indices.size() / 3);
		for (std::size_t i = 0; i < triangles.size(); ++i)
			triangles[i] = TriIndex(part.indices[3 * i], part.indices[3 * i + 1], part.indices[3 * i + 2]);

		MeshPieceStruct data;
		data.vertexCount = static_cast<int>(count);
		data.polygonCount = static_cast<int>(triangles.size());
		data.vertices = positions.data();
		data.normals = normals.data();
		data.polygons = triangles.data();
		data.uv[0] = first.data();
		data.uvSource[0] = look.first;
		data.uv[1] = !inside && look.second >= 0 ? second.data() : nullptr;
		data.uvSource[1] = look.second;
		data.colours = !inside && look.coloured ? colours.data() : nullptr;
		if (inside)
		{
			data.texture = WW3DAssetManager::Get_Instance()->Get_Texture(BROKEN_TEXTURE);
			if (m_stone == nullptr)
			{
				m_stone = NEW_REF(VertexMaterialClass, ());
				m_stone->Set_Ambient(1.0f, 1.0f, 1.0f);
				m_stone->Set_Diffuse(1.0f, 1.0f, 1.0f);
				m_stone->Set_Specular(0.0f, 0.0f, 0.0f);
				m_stone->Set_Emissive(0.0f, 0.0f, 0.0f);
				m_stone->Set_Opacity(1.0f);
				m_stone->Set_Lighting(true);
			}
			data.material = m_stone;
		}
		if (MeshModelClass *model = MeshModelClass::Create_Piece(*look.from, look.polygon, data))
		{
			const Broken::Room &room = broken.roomOf(part);
			TheDX8MeshRenderer.Set_Group(broken.group, room.vertices, room.indices); // few buffers, few calls
			model->Register_For_Rendering();
			TheDX8MeshRenderer.Set_Group(0);
			piece.models.push_back(model);
		}
		REF_PTR_RELEASE(data.texture);
	}

	// a little smaller, so that neighbours do not start inside of each other
	std::vector<float> points = chunk.points;
	for (float &value : points)
		value *= 0.92f;
	piece.shape = world.makeHull(points.data(), static_cast<int>(points.size() / 3));
}

Bool W3DCollapse::isSeen(const Coord3D &place, Real radius)
{
	if (ThePartitionManager != nullptr && ThePartitionManager->getShroudStatusForPlayer(rts::getObservedOrLocalPlayer()->getPlayerIndex(), &place) != CELLSHROUD_CLEAR)
		return FALSE;
	if (TheTacticalView == nullptr)
		return FALSE;
	Coord3D corners[4];
	TheTacticalView->getScreenCornerWorldPointsAtZ(&corners[0], &corners[1], &corners[2], &corners[3], place.z);
	Coord3D low = corners[0], high = corners[0];
	for (const Coord3D &corner : corners)
	{
		low.x = std::min(low.x, corner.x);
		low.y = std::min(low.y, corner.y);
		high.x = std::max(high.x, corner.x);
		high.y = std::max(high.y, corner.y);
	}
	return place.x > low.x - radius && place.x < high.x + radius && place.y > low.y - radius && place.y < high.y + radius;
}

void W3DCollapse::collectCasters(ShadowDepthClass &depth) const
{
	for (const std::unique_ptr<Fall> &fall : m_falls)
		for (RenderObjClass *model : fall->standIns)
			if (model != nullptr)
				depth.Add(model);
}

/// The pieces take the place of the building. They come loose one after the other.
void W3DCollapse::start(Fall &fall, double time)
{
	fall.started = TRUE;
	for (RenderObjClass *&model : fall.standIns)
		Fall::remove(model);
	fall.standIns.clear();
	const std::vector<Piece> &pieces = fall.what->pieces;
	const Real top = std::max(fall.what->top, 1.0f);
	for (std::size_t i = 0; i < pieces.size(); ++i)
	{
		if (pieces[i].models.empty())
			continue;
		RenderObjClass *model = NEW_REF(RubbleClass, (pieces[i].models));
		Matrix3D place(true);
		place.Set_Translation(Vector3(pieces[i].centre.x, pieces[i].centre.y, pieces[i].centre.z));
		Matrix3D::Multiply(fall.place, place, &place);
		model->Set_Transform(place);
		W3DPieceCloud::Entry *entry = TheW3DPieceCloud->add(model);
		// The lower parts give way first, what stands on them follows.
		const Real high = pieces[i].centre.z / top;
		const double when = fall.blown ? time + fall.dice(0.0f, 0.06f) : time + 0.30f * high + fall.dice(0.0f, 0.18f);
		fall.waiting.push_back({ model, entry, static_cast<Int>(i), when });
	}
}

/// Too many vertices: what was not needed for the longest time is computed again when it is needed. Pieces that lie around keep theirs.
void W3DCollapse::makeRoom(PhysicsWorld &world)
{
	Int vertices = 0;
	for (const auto &entry : m_known)
		if (entry.second->ready)
			vertices += entry.second->vertices();
	while (vertices > MOST_VERTICES)
	{
		auto oldest = m_known.end();
		for (auto it = m_known.begin(); it != m_known.end(); ++it)
		{
			Bool inUse = !it->second->ready || it->second->vertices() == 0;
			for (const auto &fall : m_falls)
				inUse = inUse || fall->what == it->second.get();
			if (!inUse && (oldest == m_known.end() || it->second->used < oldest->second->used))
				oldest = it;
		}
		if (oldest == m_known.end())
			return;
		vertices -= oldest->second->vertices();
		for (const Piece &piece : oldest->second->pieces)
			world.forgetShape(piece.shape);
		m_known.erase(oldest);
	}
}

//-------------------------------------------------------------------------------------------------
void W3DCollapse::update(double time, PhysicsWorld &world, std::vector<FallingPiece> &out, Int room)
{
	for (const DrawableID id : m_damaged)
		if (Drawable *draw = TheGameClient->findDrawableByID(id))
			if (isSeen(*draw->getPosition(), 400.0f))
				if (Broken *broken = brokenOf(draw))
					broken->used = time;
	m_damaged.clear();

	// Is it really gone? The drawable has its new model now, or does not exist any more.
	for (std::size_t i = 0; i < m_falls.size();)
	{
		Fall &fall = *m_falls[i];
		Bool keep = TRUE;
		if (fall.begin < 0.0)
		{
			fall.begin = time;
			fall.what->used = time;
			if (!fall.sure)
			{
				Drawable *draw = TheGameClient->findDrawableByID(fall.drawable);
				fall.blown = draw == nullptr;
				if (draw != nullptr)
				{
					std::vector<RenderObjClass *> models;
					draw->getDrawModules(); // the model for the new state
					collectModels(draw, models);
					keep = nameOf(models) != fall.name; // still stands there, nothing falls
				}
			}
			if (keep)
				for (RenderObjClass *model : fall.standIns)
					W3DDisplay::m_3DScene->Add_Render_Object(model);
		}
		if (!fall.started && time - fall.begin > LONGEST_WAIT)
			keep = FALSE;
		if (!keep)
			m_falls.erase(m_falls.begin() + i);
		else
			++i;
	}

	// Models of pieces that have been computed, some in each picture.
	const auto begin = std::chrono::steady_clock::now();
	const auto spent = [&]() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count(); };
	for (const Bool urgent : { TRUE, FALSE })
		for (auto &entry : m_known)
		{
			Broken &broken = *entry.second;
			if (broken.ready || broken.useless || !broken.job || !broken.job->done.load(std::memory_order_acquire))
				continue;
			Bool wanted = FALSE;
			for (const auto &fall : m_falls)
				wanted = wanted || fall->what == &broken;
			if (wanted != urgent)
				continue;
			if (broken.pieces.empty())
			{
				broken.pieces.resize(broken.job->chunks.size());
				broken.top = broken.reach = 1.0f;
				broken.group = ++m_groups;
				for (const Chunk &chunk : broken.job->chunks)
				{
					for (const ChunkPart &part : chunk.parts)
					{
						Broken::Room &room = broken.roomOf(part);
						room.vertices += static_cast<Int>(part.vertices.size());
						room.indices += static_cast<Int>(part.indices.size());
					}
					broken.top = std::max(broken.top, chunk.centre.z);
					broken.reach = std::max(broken.reach, std::sqrt(chunk.centre.x * chunk.centre.x + chunk.centre.y * chunk.centre.y));
				}
			}
			std::size_t next = 0;
			while (next < broken.pieces.size() && broken.pieces[next].shape != 0)
				++next;
			while (next < broken.pieces.size() && spent() < (urgent ? HURRY_MS : PREPARE_MS))
			{
				const double before = spent();
				make(broken, broken.pieces[next++], world);
				m_longestMake = std::max(m_longestMake, spent() - before);
			}
			if (next == broken.pieces.size())
			{
				broken.ready = TRUE;
				broken.useless = broken.pieces.empty();
				broken.job.reset();
				if (LanSelfTest_isActive())
				{
					char text[320];
					snprintf(text, sizeof(text), "PHYSICS broken pieces=%d looks=%d vertices=%d+%d+%d+%d indices=%d+%d+%d+%d known=%d longest_make_ms=%.2f %.200s", static_cast<Int>(broken.pieces.size()), static_cast<Int>(broken.looks.size()),
						broken.rooms[0].vertices, broken.rooms[1].vertices, broken.rooms[2].vertices, broken.rooms[3].vertices, broken.rooms[0].indices, broken.rooms[1].indices, broken.rooms[2].indices, broken.rooms[3].indices,
						static_cast<Int>(m_known.size()), m_longestMake, entry.first.c_str());
					LanSelfTest_log(text);
				}
			}
		}

	makeRoom(world);

	for (std::size_t i = 0; i < m_falls.size();)
	{
		Fall &fall = *m_falls[i];
		const std::vector<Piece> &pieces = fall.what->pieces;
		if (!fall.started && fall.what->ready)
		{
			if (static_cast<Int>(pieces.size()) + static_cast<Int>(out.size()) > room)
			{
				m_falls.erase(m_falls.begin() + i); // too much at once, it disappears as before
				continue;
			}
			const double before = spent();
			start(fall, time);
			m_longestStart = std::max(m_longestStart, spent() - before);
			++m_fallen;
		}
		Quaternion turn = Build_Quaternion(fall.place);
		for (std::size_t k = 0; k < fall.waiting.size();)
		{
			Fall::Waiting &wait = fall.waiting[k];
			if (time < wait.when)
			{
				++k;
				continue;
			}
			const Piece &piece = pieces[wait.piece];
			FallingPiece falling;
			falling.model = wait.model;
			falling.entry = wait.entry;
			falling.building = fall.place.Get_Translation();
			falling.reach = fall.what->reach;
			falling.cloudUntil = fall.begin + CLOUD;
			falling.shape = piece.shape;
			falling.radius = piece.radius;
			PieceDesc &desc = falling.start;
			desc.shape = piece.shape;
			desc.material = piece.material;
			desc.time = wait.when;
			desc.pose.position = toVec(wait.model->Get_Position());
			desc.pose.rotation = { turn.X, turn.Y, turn.Z, turn.W };
			const Real high = std::clamp(piece.height / std::max(fall.what->top, 1.0f), 0.0f, 1.0f), light = std::clamp(6.0f / std::max(piece.radius, 1.0f), 0.4f, 1.6f);
			Vector3 out_ = fall.place.Rotate_Vector(Vector3(piece.centre.x, piece.centre.y, 0.0f)) * (1.0f / fall.what->reach);
			const Real speed = fall.blown ? fall.dice(14.0f, 38.0f) * light : fall.dice(3.0f, 13.0f) * (1.2f - high);
			desc.velocity = { out_.X * speed + fall.dice(-3.0f, 3.0f), out_.Y * speed + fall.dice(-3.0f, 3.0f), fall.blown ? fall.dice(-4.0f, 1.0f) + fall.dice(0.0f, 26.0f) * high * light : 0.0f };
			const Real spin = fall.blown ? 3.0f * light : 0.9f;
			desc.spin = { fall.dice(-spin, spin), fall.dice(-spin, spin), fall.dice(-0.5f * spin, 0.5f * spin) };
			desc.freshTime = 0.45f;
			out.push_back(falling);
			fall.waiting[k] = fall.waiting.back();
			fall.waiting.pop_back();
		}
		if (fall.started && fall.waiting.empty())
			m_falls.erase(m_falls.begin() + i);
		else
			++i;
	}
}
