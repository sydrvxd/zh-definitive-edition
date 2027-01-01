// Definitive Edition: draws objects into the shadow map, only their distance from the sun counts.

#include "shadowdepth.h"

#include "dx8fvf.h"
#include "dx8indexbuffer.h"
#include "dx8polygonrenderer.h"
#include "dx8renderer.h"
#include "dx8vertexbuffer.h"
#include "dx8wrapper.h"
#include "hlod.h"
#include "WWMath/matrix4.h"
#include "mesh.h"
#include "meshmdl.h"
#include "Renderer.h"
#include "shader.h"
#include "skingpu.h"
#include "texture.h"
#include "vertmaterial.h"
#include "wave.h"

#include "Definitive/Diagnostics/PerfStats.h"

#include <algorithm>
#include <unordered_map>

void ShadowDepthClass::Begin(const Matrix3D & sun_camera, float half_size, int points)
{
	Forget_Deformed();
	Outline.clear();
	SunCamera = sun_camera;
	HalfSize = half_size;
	UnitSize = points / (2.0f * half_size);
	Rigid.clear();
	Skins.clear();
	Places.clear();
	Solid.clear();
}

bool ShadowDepthClass::Is_Outside(const SphereClass & sphere) const
{
	const Vector3 from = sphere.Center - SunCamera.Get_Translation();
	const float reach = HalfSize + sphere.Radius;
	const float x = Vector3::Dot_Product(from, SunCamera.Get_X_Vector()), y = Vector3::Dot_Product(from, SunCamera.Get_Y_Vector());
	if (WWMath::Fabs(x) > reach || WWMath::Fabs(y) > reach) {
		return true;
	}
	for (const Vector3 & side : Outline) {
		if (side.X * x + side.Y * y - side.Z > sphere.Radius) {
			return true;
		}
	}
	return false;
}

void ShadowDepthClass::Set_Visible(const Vector3 * points, int count)
{
	// the convex outline of the points as the sun sees them
	std::vector<Vector2> flat;
	for (int i = 0; i < count; ++i) {
		const Vector3 from = points[i] - SunCamera.Get_Translation();
		flat.push_back(Vector2(Vector3::Dot_Product(from, SunCamera.Get_X_Vector()), Vector3::Dot_Product(from, SunCamera.Get_Y_Vector())));
	}
	std::sort(flat.begin(), flat.end(), [](const Vector2 & a, const Vector2 & b) { return a.X != b.X ? a.X < b.X : a.Y < b.Y; });
	std::vector<Vector2> hull;
	for (int half = 0; half < 2; ++half) {
		const size_t start = hull.size();
		for (const Vector2 & p : flat) {
			while (hull.size() >= start + 2) {
				const Vector2 & a = hull[hull.size() - 2], & b = hull.back();
				if ((b.X - a.X) * (p.Y - a.Y) - (b.Y - a.Y) * (p.X - a.X) > 0.0f) {
					break;
				}
				hull.pop_back();
			}
			hull.push_back(p);
		}
		if (!hull.empty()) {
			hull.pop_back();	// the first point of the other half
		}
		std::reverse(flat.begin(), flat.end());
	}
	Outline.clear();
	for (size_t i = 0; hull.size() >= 3 && i < hull.size(); ++i) {
		const Vector2 & a = hull[i], & b = hull[(i + 1) % hull.size()];
		const float nx = b.Y - a.Y, ny = a.X - b.X, length = WWMath::Sqrt(nx * nx + ny * ny);	// outwards, the outline runs anticlockwise
		if (length > 0.01f) {
			Outline.push_back(Vector3(nx / length, ny / length, (nx * a.X + ny * a.Y) / length + 5.0f));
		}
	}
}

namespace
{
struct DeformedStruct { size_t First; int Count; };
std::unordered_map<const MeshClass *, DeformedStruct> s_deformed;
std::vector<Vector3> s_positions, s_normals;
}

bool ShadowDepthClass::Find_Deformed(const MeshClass * mesh, int count, const Vector3 ** positions, const Vector3 ** normals)
{
	const auto it = s_deformed.find(mesh);
	if (it == s_deformed.end() || it->second.Count != count) {
		return false;
	}
	*positions = &s_positions[it->second.First];
	*normals = &s_normals[it->second.First];
	return true;
}

void ShadowDepthClass::Forget_Deformed()
{
	s_deformed.clear();
	s_positions.clear();
	s_normals.clear();
}

void ShadowDepthClass::Add(RenderObjClass * object)
{
	if (!object->Is_Not_Hidden_At_All()) {
		return;
	}
	if (object->Class_ID() == RenderObjClass::CLASSID_MESH) {
		Add_Mesh(static_cast<MeshClass *>(object));
		return;
	}
	if (object->Class_ID() != RenderObjClass::CLASSID_HLOD && object->Get_Num_Sub_Objects() == 0) {
		return;	// lines, particles and the like
	}
	if (Is_Outside(object->Get_Bounding_Sphere())) {
		return;
	}
	if (object->Class_ID() != RenderObjClass::CLASSID_HLOD) {	// pieces of buildings are some meshes together
		for (int i = 0; i < object->Get_Num_Sub_Objects(); ++i) {
			if (RenderObjClass * part = object->Get_Sub_Object(i)) {
				Add(part);
				part->Release_Ref();
			}
		}
		return;
	}
	HLodClass * hlod = static_cast<HLodClass *>(object);
	hlod->Update_Sub_Objects_If_Needed();
	const int lod = hlod->Get_LOD_Level();
	for (int i = 0; i < hlod->Get_Lod_Model_Count(lod); ++i) {
		Add(hlod->Peek_Lod_Model(lod, i));
	}
	for (int i = 0; i < hlod->Get_Additional_Model_Count(); ++i) {
		Add(hlod->Peek_Additional_Model(i));
	}
}

void ShadowDepthClass::Add_Tree(MeshClass * mesh, const Matrix3D * place)
{
	Add_Mesh(mesh, true, place);
}

const Matrix3D & ShadowDepthClass::Place_Of(const PartStruct & part) const
{
	return part.Place < 0 ? part.Mesh->Get_Transform() : Places[part.Place];
}

void ShadowDepthClass::Add_Mesh(MeshClass * mesh, bool always, const Matrix3D * place)
{
	MeshModelClass * model = mesh->Peek_Model();
	const bool forced = model->Get_Flag(MeshGeometryClass::CAST_SHADOW) != 0 || always;
	const bool skin = model->Get_Flag(MeshGeometryClass::SKIN) != 0;
	if ((mesh->Is_Translucent() || mesh->Is_Alpha()) && !forced) {
		return;	// glass, light and smoke
	}
	if (model->Get_Flag(MeshGeometryClass::ALIGNED) || model->Get_Flag(MeshGeometryClass::ORIENTED) || model->Get_Sort_Level() != SORT_LEVEL_NONE) {
		return;	// pictures that turn towards the camera, water
	}
	if (place) {
		SphereClass sphere;
		mesh->Get_Obj_Space_Bounding_Sphere(sphere);
		sphere.Transform(*place);
		if (skin || Is_Outside(sphere)) {
			return;
		}
	} else if (!skin && Is_Outside(mesh->Get_Bounding_Sphere())) {
		return;
	}
	if (model->PolygonRendererList.Is_Empty()) {
		model->Register_For_Rendering();
	}
	int number = -1;
	if (place) {
		number = static_cast<int>(Places.size());
		Places.push_back(*place);
	}
	const int level = mesh->Choose_Shadow_Level(UnitSize);
	for (DX8PolygonRendererListIterator it(&model->PolygonRendererList); !it.Is_Done(); it.Next()) {
		DX8PolygonRendererClass * renderer = it.Peek_Obj();
		if (renderer->Get_Pass() != 0 || renderer->Get_Level_Count(level) == 0) {
			continue;
		}
		DX8TextureCategoryClass * category = renderer->Get_Texture_Category();
		const ShaderClass shader = category->Get_Shader();
		if (shader.Get_Dst_Blend_Func() != ShaderClass::DSTBLEND_ZERO && !forced) {
			continue;
		}
		const bool holes = shader.Get_Alpha_Test() == ShaderClass::ALPHATEST_ENABLE || shader.Get_Src_Blend_Func() == ShaderClass::SRCBLEND_SRC_ALPHA;
		(skin ? Skins : Rigid).push_back({ renderer, holes ? category->Peek_Texture(0) : nullptr, mesh, 0, level, number });
	}
}

void ShadowDepthClass::Set_Part_Texture(TextureClass * texture)
{
	if (StateKnown && texture == LastTexture) {
		return;
	}
	Renderer::Set_Texture(0, texture);
	Renderer::Set_Shader(texture ? ShaderClass::_PresetATestSpriteShader : ShaderClass::_PresetOpaqueShader);
	LastTexture = texture;
	StateKnown = true;
}

void ShadowDepthClass::Render_Part(const PartStruct & part)
{
	const WaveStruct * wave = part.Mesh->Peek_Model()->Wave.get();
	Renderer::Set_Transform(RenderTransform_World, Place_Of(part));
	Begin_Wave(wave, Place_Of(part));
	part.Renderer->Render(0, part.Level);
	End_Wave(wave);
}

bool ShadowDepthClass::Draw_Batch(bool strip)
{
	Renderer::Set_World_Identity();
	Renderer::Set_Index_Buffer_Index_Offset(0);
	return DX8Wrapper::Draw_Batch(strip, Batch.data(), static_cast<unsigned>(Batch.size()), Transforms.data(), static_cast<unsigned>(Transforms.size()));
}

unsigned ShadowDepthClass::Render_Rigid()
{
	unsigned triangles = 0;
	std::sort(Rigid.begin(), Rigid.end(), [](const PartStruct & a, const PartStruct & b) {
		DX8FVFCategoryContainer * ca = a.Renderer->Get_Texture_Category()->Get_Container();
		DX8FVFCategoryContainer * cb = b.Renderer->Get_Texture_Category()->Get_Container();
		if (ca != cb) return ca < cb;
		if (a.Texture != b.Texture) return a.Texture < b.Texture;
		if (a.Renderer->Is_Strip() != b.Renderer->Is_Strip()) return b.Renderer->Is_Strip();
		if (a.Renderer != b.Renderer) return a.Renderer < b.Renderer;
		return a.Level < b.Level;
	});
	DX8RigidFVFCategoryContainer * last = nullptr;
	for (size_t i = 0; i < Rigid.size(); ) {
		// everything with the same buffers and the same texture goes to the graphics card in one piece
		const PartStruct first = Rigid[i];
		const bool strip = first.Renderer->Is_Strip();
		DX8RigidFVFCategoryContainer * container = static_cast<DX8RigidFVFCategoryContainer *>(first.Renderer->Get_Texture_Category()->Get_Container());
		if (container != last) {
			Renderer::Set_Vertex_Buffer(container->Peek_Vertex_Buffer());
			Renderer::Set_Index_Buffer(container->Peek_Index_Buffer(), 0);
			last = container;
		}
		Set_Part_Texture(first.Texture);
		Transforms.clear();
		Batch.clear();
		size_t end = i;
		const DX8PolygonRendererClass * last_renderer = nullptr;
		int last_level = 0;
		for (; end < Rigid.size(); ++end) {
			const PartStruct & part = Rigid[end];
			if (part.Texture != first.Texture || part.Renderer->Is_Strip() != strip || part.Renderer->Get_Texture_Category()->Get_Container() != container) {
				break;
			}
			triangles += part.Renderer->Get_Level_Count(part.Level) / 3;
			if (part.Mesh->Peek_Model()->Wave) {
				Render_Part(part);	// cloth needs values of its own
				continue;
			}
			if (part.Renderer != last_renderer || part.Level != last_level) {
				Batch.push_back(part.Renderer->Get_Batch_Part(static_cast<unsigned>(Transforms.size()), 0u, part.Level));
				last_renderer = part.Renderer;
				last_level = part.Level;
			}
			Transforms.push_back(Place_Of(part));
			++Batch.back().instanceCount;
		}
		if (!Batch.empty()) {
			if (!Draw_Batch(strip)) {
				for (size_t k = i; k < end; ++k) {
					if (!Rigid[k].Mesh->Peek_Model()->Wave) {
						Render_Part(Rigid[k]);
					}
				}
			}
		}
		i = end;
	}
	return triangles;
}

unsigned ShadowDepthClass::Render_Solid()
{
	unsigned triangles = 0;
	const DX8FVFCategoryContainer * last = nullptr;
	for (size_t i = 0, end = 0; i < Solid.size(); i = end) {
		const SolidStruct first = Solid[i];
		const bool strip = first.Renderer->Is_Strip();
		if (first.Container != last) {
			Renderer::Set_Vertex_Buffer(static_cast<DX8RigidFVFCategoryContainer *>(first.Container)->Peek_Vertex_Buffer());
			Renderer::Set_Index_Buffer(first.Container->Peek_Index_Buffer(), 0);
			last = first.Container;
		}
		Set_Part_Texture(first.Texture);
		Transforms.clear();
		Batch.clear();
		for (end = i; end < Solid.size() && Solid[end].Container == first.Container && Solid[end].Texture == first.Texture && Solid[end].Renderer->Is_Strip() == strip; ++end) {
			DX8PolygonRendererClass * renderer = Solid[end].Renderer;
			triangles += renderer->Get_Index_Count() / 3;
			if (end == i || renderer != Solid[end - 1].Renderer) {
				Batch.push_back({ renderer->Get_Index_Offset(), renderer->Get_Index_Count(), static_cast<unsigned>(Transforms.size()), 0u, 0 });
			}
			++Batch.back().instanceCount;
			Transforms.push_back(*Solid[end].Place);
		}
		if (!Draw_Batch(strip)) {
			for (size_t k = i; k < end; ++k) {
				Renderer::Set_Transform(RenderTransform_World, *Solid[k].Place);
				Solid[k].Renderer->Render(0);
			}
		}
	}
	return triangles;
}

// The figures whose vertices the graphics card moves. They are taken out of the list, the rest stays for the processor.
unsigned ShadowDepthClass::Render_Gpu_Skins()
{
	unsigned triangles = 0;
	const MeshClass * last_mesh = nullptr;
	for (const PartStruct & part : Skins) {
		if (part.Mesh != last_mesh) {
			SkinGpuClass::Prepare(part.Mesh);
			last_mesh = part.Mesh;
		}
	}
	const auto begin = std::stable_partition(Skins.begin(), Skins.end(), [](const PartStruct & part) { return part.Mesh->Get_First_Bone() < 0; });
	const auto same = [](const PartStruct & a, const PartStruct & b) {
		return a.Renderer->Get_Mesh_Model_Class() == b.Renderer->Get_Mesh_Model_Class() && a.Texture == b.Texture &&
			a.Renderer->Get_Texture_Category()->Get_Container() == b.Renderer->Get_Texture_Category()->Get_Container();
	};
	std::sort(begin, Skins.end(), [](const PartStruct & a, const PartStruct & b) {
		DX8FVFCategoryContainer * ca = a.Renderer->Get_Texture_Category()->Get_Container();
		DX8FVFCategoryContainer * cb = b.Renderer->Get_Texture_Category()->Get_Container();
		if (ca != cb) return ca < cb;
		if (a.Renderer->Get_Mesh_Model_Class() != b.Renderer->Get_Mesh_Model_Class()) return a.Renderer->Get_Mesh_Model_Class() < b.Renderer->Get_Mesh_Model_Class();
		if (a.Texture != b.Texture) return a.Texture < b.Texture;
		if (a.Renderer != b.Renderer) return a.Renderer < b.Renderer;
		return a.Level < b.Level;
	});
	Renderer::Set_World_Identity();
	for (auto first = begin; first != Skins.end(); ) {
		Batch.clear();
		FirstBones.clear();
		const DX8PolygonRendererClass * last_renderer = nullptr;
		int last_level = 0;
		auto part = first;
		for (; part != Skins.end() && same(*first, *part); ++part) {
			if (part->Renderer != last_renderer || part->Level != last_level) {
				Batch.push_back(part->Renderer->Get_Batch_Part(static_cast<unsigned>(FirstBones.size()), 0, part->Level));
				last_renderer = part->Renderer;
				last_level = part->Level;
			}
			FirstBones.push_back(static_cast<unsigned>(part->Mesh->Get_First_Bone()));
			++Batch.back().instanceCount;
			triangles += part->Renderer->Get_Level_Count(part->Level) / 3;
		}
		Renderer::Set_Index_Buffer(first->Renderer->Get_Texture_Category()->Get_Container()->Peek_Index_Buffer(), 0);
		Set_Part_Texture(first->Texture);
		SkinGpuClass::Draw(first->Renderer->Get_Mesh_Model_Class(), Batch.data(), static_cast<unsigned>(Batch.size()), FirstBones.data(), static_cast<unsigned>(FirstBones.size()));
		first = part;
	}
	Skins.erase(begin, Skins.end());
	return triangles;
}

unsigned ShadowDepthClass::Render_Skins()
{
	unsigned triangles = Render_Gpu_Skins();
	Renderer::Set_World_Identity();
	for (size_t i = 0; i < Skins.size(); ) {
		// as many figures as fit into one vertex buffer
		constexpr int kMaxVertices = 60000;
		int vertices = 0;
		size_t end = i;
		MeshClass * last_mesh = nullptr;
		int base = 0;
		while (end < Skins.size()) {
			if (Skins[end].Mesh != last_mesh) {
				const int count = Skins[end].Mesh->Peek_Model()->Get_Vertex_Count();
				if (vertices + count > kMaxVertices) {
					break;
				}
				last_mesh = Skins[end].Mesh;
				base = vertices;
				vertices += count;
			}
			Skins[end].BaseVertex = base;
			++end;
		}
		if (end == i) {
			++i;	// too big for one buffer
			continue;
		}
		Renderer::Set_Vertex_Buffer(nullptr);
		DynamicVBAccessClass buffer(BUFFER_TYPE_DYNAMIC_DX8, dynamic_fvf_type, static_cast<unsigned short>(vertices));
		{
			Definitive::Diagnostics::PerfStats::ScopedNsTimer timer(&Definitive::Diagnostics::PerfStats::addSkinBendNs);
			Definitive::Diagnostics::PerfStats::addSkinBendVertices(vertices);
			DynamicVBAccessClass::WriteLockClass lock(&buffer);
			VertexFormatXYZNDUV2 * to = lock.Get_Formatted_Vertex_Array();
			last_mesh = nullptr;
			for (size_t k = i; k < end; ++k) {
				MeshClass * mesh = Skins[k].Mesh;
				if (mesh == last_mesh) {
					continue;
				}
				last_mesh = mesh;
				const int count = mesh->Peek_Model()->Get_Vertex_Count();
				const size_t first = s_positions.size();
				s_positions.resize(first + count);
				s_normals.resize(first + count);
				mesh->Get_Deformed_Vertices(&s_positions[first], &s_normals[first]);
				s_deformed[mesh] = { first, count };
				const Vector3 * positions = &s_positions[first];
				const Vector2 * uv = mesh->Peek_Model()->Get_UV_Array_By_Index(0);
				for (int v = 0; v < count; ++v, ++to) {
					to->x = positions[v].X;
					to->y = positions[v].Y;
					to->z = positions[v].Z;
					to->nx = to->ny = 0.0f;
					to->nz = 1.0f;
					to->diffuse = 0xffffffff;
					to->u1 = uv ? uv[v].X : 0.0f;
					to->v1 = uv ? uv[v].Y : 0.0f;
					to->u2 = to->v2 = 0.0f;
				}
			}
		}
		Renderer::Set_Vertex_Buffer(buffer);
		std::sort(Skins.begin() + i, Skins.begin() + end, [](const PartStruct & a, const PartStruct & b) {
			DX8FVFCategoryContainer * ca = a.Renderer->Get_Texture_Category()->Get_Container();
			DX8FVFCategoryContainer * cb = b.Renderer->Get_Texture_Category()->Get_Container();
			if (ca != cb) return ca < cb;
			if (a.Texture != b.Texture) return a.Texture < b.Texture;
			if (a.Renderer->Is_Strip() != b.Renderer->Is_Strip()) return b.Renderer->Is_Strip();
			return a.BaseVertex < b.BaseVertex;
		});
		Transforms.assign(1, Matrix3D(true));	// the bones have already moved the vertices into the world
		DX8FVFCategoryContainer * last = nullptr;
		for (size_t k = i; k < end; ) {
			const PartStruct & first = Skins[k];
			const bool strip = first.Renderer->Is_Strip();
			DX8FVFCategoryContainer * container = first.Renderer->Get_Texture_Category()->Get_Container();
			if (container != last) {
				Renderer::Set_Index_Buffer(container->Peek_Index_Buffer(), 0);
				last = container;
			}
			Set_Part_Texture(first.Texture);
			Batch.clear();
			size_t next = k;
			for (; next < end && Skins[next].Texture == first.Texture && Skins[next].Renderer->Is_Strip() == strip &&
				Skins[next].Renderer->Get_Texture_Category()->Get_Container() == container; ++next) {
				DX8PolygonRendererClass * renderer = Skins[next].Renderer;
				Batch.push_back(renderer->Get_Batch_Part(0u, 1u, Skins[next].Level));
				Batch.back().baseVertex = Skins[next].BaseVertex;
				triangles += Batch.back().indexCount / 3;
			}
			if (!Draw_Batch(strip)) {
				for (size_t m = k; m < next; ++m) {
					Skins[m].Renderer->Render(Skins[m].BaseVertex, Skins[m].Level);
				}
			}
			k = next;
		}
		i = end;
	}
	return triangles;
}

unsigned ShadowDepthClass::Render(float depth_range)
{
	Matrix3D view;
	SunCamera.Get_Orthogonal_Inverse(view);
	const float scale = 1.0f / HalfSize;
	const Matrix4x4 projection(
		Vector4(scale, 0.0f, 0.0f, 0.0f),
		Vector4(0.0f, scale, 0.0f, 0.0f),
		Vector4(0.0f, 0.0f, -1.0f / depth_range, 0.0f),
		Vector4(0.0f, 0.0f, 0.0f, 1.0f));
	Renderer::Set_Transform(RenderTransform_View, view);
	Renderer::Set_Transform(RenderTransform_Projection, projection);

	VertexMaterialClass * material = VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	Renderer::Set_Material(material);
	REF_PTR_RELEASE(material);
	for (int stage = 1; stage < MeshMatDescClass::MAX_TEX_STAGES; ++stage) {
		Renderer::Set_Texture(stage, nullptr);
	}
	StateKnown = false;
	unsigned triangles = Render_Rigid();
	triangles += Render_Solid();
	triangles += Render_Skins();
	Renderer::Set_Texture(0, nullptr);
	Renderer::Set_Vertex_Buffer(nullptr);
	Renderer::Set_Index_Buffer(nullptr, 0);
	return triangles;
}
