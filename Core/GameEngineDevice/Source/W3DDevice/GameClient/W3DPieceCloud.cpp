// Definitive Edition: see W3DPieceCloud.h

#include "W3DDevice/GameClient/W3DPieceCloud.h"

#include "W3DDevice/GameClient/W3DDisplay.h"
#include "W3DDevice/GameClient/W3DScene.h"
#include "WW3D2/camera.h"
#include "WW3D2/hlod.h"
#include "WW3D2/mesh.h"
#include "WW3D2/rinfo.h"
#include "WW3D2/shadowdepth.h"

#include <algorithm>
#include <chrono>

W3DPieceCloud *TheW3DPieceCloud = nullptr;

namespace
{
struct Stopwatch
{
	explicit Stopwatch(double &sum) : sum(sum), begin(std::chrono::steady_clock::now()) {}
	~Stopwatch() { sum += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count(); }
	double &sum;
	const std::chrono::steady_clock::time_point begin;
};

constexpr Real SMALLEST_CASTER = 1.5f;	// the shadow of smaller pieces is not seen

void collectParts(RenderObjClass *model, std::vector<RenderObjClass *> &parts)
{
	if (!model->Is_Not_Hidden_At_All())
		return;
	if (model->Class_ID() == RenderObjClass::CLASSID_HLOD)
	{
		HLodClass *lod = static_cast<HLodClass *>(model);
		const Int level = lod->Get_LOD_Level();
		for (Int i = 0; i < lod->Get_Lod_Model_Count(level); ++i)
			collectParts(lod->Peek_Lod_Model(level, i), parts);
		for (Int i = 0; i < lod->Get_Additional_Model_Count(); ++i)
			collectParts(lod->Peek_Additional_Model(i), parts);
	}
	else if (model->Class_ID() != RenderObjClass::CLASSID_MESH && model->Get_Num_Sub_Objects() > 0)
	{
		for (Int i = 0; i < model->Get_Num_Sub_Objects(); ++i)
			if (RenderObjClass *part = model->Get_Sub_Object(i))
			{
				collectParts(part, parts);
				part->Release_Ref(); // the model still has it
			}
	}
	else
		parts.push_back(model);
}
}

W3DPieceCloud::~W3DPieceCloud()
{
	if (Peek_Scene() != nullptr)
		Remove();
}

W3DPieceCloud::Entry *W3DPieceCloud::add(RenderObjClass *model)
{
	const Bool hidden = !model->Is_Not_Hidden_At_All();
	if (hidden)
		model->Set_Hidden(FALSE);
	if (model->Peek_Scene() != nullptr)
		model->Remove();
	auto entry = std::make_unique<Entry>();
	entry->model = model;
	entry->hidden = hidden;
	entry->place = model->Get_Transform();
	const SphereClass &sphere = model->Get_Bounding_Sphere();
	entry->radius = (sphere.Center - model->Get_Position()).Length() + sphere.Radius;
	std::vector<RenderObjClass *> parts;
	collectParts(model, parts);
	Matrix3D back;
	entry->place.Get_Inverse(back);
	entry->whole = TRUE;
	for (RenderObjClass *part : parts)
		if (part->Class_ID() == CLASSID_MESH && DX8MeshRendererClass::Is_Solid(static_cast<MeshClass *>(part)))
		{
			const Matrix3D &place = part->Get_Transform();
			entry->meshes.push_back({ static_cast<MeshClass *>(part), back, place });
			Matrix3D::Multiply(back, place, &entry->meshes.back().inside);
			entry->whole = entry->whole && memcmp(&place, &entry->place, sizeof(place)) == 0;
		}
		else
			entry->others.push_back(part);
	collect(*entry);
	entry->index = count();
	m_entries.push_back(std::move(entry));
	if (Peek_Scene() == nullptr && W3DDisplay::m_3DScene != nullptr)
	{
		Set_Force_Visible(TRUE); // every piece is looked at in Render()
		W3DDisplay::m_3DScene->Add_Render_Object(this);
	}
	return m_entries.back().get();
}

void W3DPieceCloud::remove(Entry *entry)
{
	const Int place = entry->index;
	entry->gone = TRUE;
	if (!entry->meshes.empty())
		m_gone.push_back(std::move(m_entries[place]));
	if (place + 1 < count())
	{
		m_entries[place] = std::move(m_entries.back());
		m_entries[place]->index = place;
	}
	m_entries.pop_back();
	if (m_entries.empty() && Peek_Scene() != nullptr)
		Remove();
}

void W3DPieceCloud::move(Entry *entry, const Matrix3D &place)
{
	entry->place = place;
	if (!entry->whole)
		for (Mesh &mesh : entry->meshes)
			Matrix3D::Multiply(place, mesh.inside, &mesh.place);
	if (!entry->others.empty())
		entry->model->Set_Transform(place);
}

void W3DPieceCloud::hide(Entry *entry, Bool hidden)
{
	entry->hidden = hidden;
}

void W3DPieceCloud::setNoCaster(Entry *entry)
{
	entry->caster = FALSE;
}

void W3DPieceCloud::collect(const Entry &entry)
{
	static std::vector<DX8MeshRendererClass::SolidPart> solid;
	solid.clear();
	for (const Mesh &mesh : entry.meshes)
		DX8MeshRendererClass::Collect_Solid(mesh.mesh, entry.whole ? &entry.place : &mesh.place, solid);
	for (const DX8MeshRendererClass::SolidPart &part : solid)
		m_parts.push_back({ part, &entry });
}

/// Only what is new has to be sorted.
void W3DPieceCloud::sort() const
{
	if (!m_gone.empty()) // in front of everything else, their models do not exist any more
	{
		std::size_t kept = 0, sorted = 0;
		for (std::size_t i = 0; i < m_parts.size(); ++i)
			if (!m_parts[i].entry->gone)
			{
				sorted += i < m_sorted;
				m_parts[kept++] = m_parts[i];
			}
		m_parts.resize(kept);
		m_sorted = sorted;
		m_gone.clear();
	}
	if (m_generation != TheDX8MeshRenderer.Get_Generation()) // the buffers are new
	{
		m_generation = TheDX8MeshRenderer.Get_Generation();
		m_parts.clear();
		m_sorted = 0;
		for (const std::unique_ptr<Entry> &entry : m_entries)
			const_cast<W3DPieceCloud *>(this)->collect(*entry);
	}
	if (m_sorted == m_parts.size())
		return;
	const auto before = [](const Part &a, const Part &b) { return a.solid < b.solid; };
	const auto fresh = m_parts.begin() + m_sorted;
	std::sort(fresh, m_parts.end(), before);
	std::inplace_merge(m_parts.begin(), fresh, m_parts.end(), before);
	m_sorted = m_parts.size();
}

void W3DPieceCloud::Render(RenderInfoClass &rinfo)
{
	const Stopwatch watch(msRender);
	sort();
	for (const std::unique_ptr<Entry> &entry : m_entries)
	{
		entry->seen = !entry->hidden && !rinfo.Camera.Cull_Sphere(SphereClass(entry->place.Get_Translation(), entry->radius));
		if (entry->seen)
			for (RenderObjClass *part : entry->others)
			{
				part->Render(rinfo);
				++singles;
			}
	}
	TheDX8MeshRenderer.Set_Solid_Light(rinfo.light_environment);
	for (const Part &part : m_parts)
		if (part.entry->seen)
			TheDX8MeshRenderer.Add_Solid(part.solid);
}

void W3DPieceCloud::collectCasters(ShadowDepthClass &depth) const
{
	const Stopwatch watch(msCasters);
	sort();
	for (const std::unique_ptr<Entry> &entry : m_entries)
	{
		entry->seen = entry->caster && !entry->hidden && entry->radius >= SMALLEST_CASTER && !depth.Is_Outside(SphereClass(entry->place.Get_Translation(), entry->radius));
		if (entry->seen)
			for (RenderObjClass *part : entry->others)
				depth.Add(part);
	}
	for (const Part &part : m_parts)
		if (part.entry->seen && part.solid.Pass == 0)
			depth.Add_Solid(part.solid.Renderer, part.solid.Container, part.solid.Holes, part.solid.Place);
}

void W3DPieceCloud::Get_Obj_Space_Bounding_Sphere(SphereClass &sphere) const
{
	// Only the sun shines on it: lamps of the scene are chosen by the place of a whole object, the light of explosions comes for each point.
	sphere.Init(Vector3(0.0f, 0.0f, -100000.0f), 1.0f);
}

void W3DPieceCloud::Get_Obj_Space_Bounding_Box(AABoxClass &box) const
{
	box.Init(Vector3(0.0f, 0.0f, -100000.0f), Vector3(1.0f, 1.0f, 1.0f));
}
