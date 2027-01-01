// Definitive Edition: figures whose vertices the graphics card moves with their bones.

#include "skingpu.h"

#include "dx8fvf.h"
#include "dx8vertexbuffer.h"
#include "dx8wrapper.h"
#include "htree.h"
#include "mesh.h"
#include "meshmdl.h"
#include "Renderer.h"
#include "softjoints.h"
#include "wave.h"
#include "ww3d.h"

#include "GraphicsDriver/GraphicsDriver.h"

#include <cstring>
#include <unordered_map>
#include <vector>

namespace
{
constexpr unsigned kSkinFVF = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2 | D3DFVF_TEXCOORDSIZE2(0) | D3DFVF_TEXCOORDSIZE3(1);

// for meshes with points that follow two bones
constexpr unsigned kSoftFVF = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX4 | D3DFVF_TEXCOORDSIZE2(0) | D3DFVF_TEXCOORDSIZE3(1) | D3DFVF_TEXCOORDSIZE4(2) | D3DFVF_TEXCOORDSIZE4(3);

struct SkinVertex
{
	Vector3	Position;
	Vector3	Normal;
	unsigned	Diffuse;
	Vector2	UV0;
	Vector2	UV1;
	float		Bone;
};
static_assert(sizeof(SkinVertex) == 48);

struct SoftVertex : SkinVertex
{
	Vector3	OtherPosition;
	float		Share;
	Vector3	OtherNormal;
	float		OtherBone;
};
static_assert(sizeof(SoftVertex) == 80);

struct TreeStruct { unsigned First; int Count; };

// Without pictures the last models are released only after the static variables, so this one is never destroyed.
std::unordered_map<const MeshModelClass *, DX8VertexBufferClass *> & s_buffers = *new std::unordered_map<const MeshModelClass *, DX8VertexBufferClass *>;
std::unordered_map<const HTreeClass *, TreeStruct> s_trees;	// the figures of this picture
std::vector<Matrix3D> s_bones;
unsigned s_frame = 0;
bool s_sent = false;		// the graphics card has all of s_bones
bool s_failed = false;	// the driver has refused something (for example the graphics card was lost), the processor does it for the next 100 pictures
unsigned s_failed_at = 0;

DX8VertexBufferClass * Find_Buffer(MeshModelClass * model)
{
	const auto it = s_buffers.find(model);
	if (it != s_buffers.end()) {
		return it->second;
	}
	const int count = model->Get_Vertex_Count();
	if (count <= 0 || count > 65535) {
		return nullptr;
	}
	const SoftJointsStruct * soft = model->SoftJoints.get();
	const size_t size = soft ? sizeof(SoftVertex) : sizeof(SkinVertex);
	DX8VertexBufferClass * buffer = NEW_REF(DX8VertexBufferClass, (soft ? kSoftFVF : kSkinFVF, static_cast<unsigned short>(count)));
	WWASSERT(buffer->FVF_Info().Get_FVF_Size() == size);
	const Vector3 * position = model->Get_Vertex_Array();
	const Vector3 * normal = model->Get_Vertex_Normal_Array();
	const Vector2 * uv0 = model->Get_UV_Array_By_Index(0);
	const Vector2 * uv1 = model->Get_UV_Array_By_Index(1);
	const unsigned * diffuse = model->Get_Color_Array(0, false);
	const uint16 * bone = model->Get_Vertex_Bone_Links();
	{
		VertexBufferClass::WriteLockClass lock(buffer);
		char * place = static_cast<char *>(static_cast<void *>(lock.Get_Vertex_Array()));
		for (int i = 0; i < count; ++i, place += size) {
			SkinVertex * to = reinterpret_cast<SkinVertex *>(place);
			to->Position = position[i];
			to->Normal = normal[i];
			to->Diffuse = diffuse ? diffuse[i] : 0xffffffff;
			to->UV0 = uv0 ? uv0[i] : Vector2(0.0f, 0.0f);
			to->UV1 = uv1 ? uv1[i] : Vector2(0.0f, 0.0f);
			to->Bone = bone[i];
			if (soft) {
				const SoftJointsStruct::PointStruct & point = soft->Points[i];
				SoftVertex * more = static_cast<SoftVertex *>(to);
				more->OtherPosition = point.Position;
				more->Share = point.Share / 65535.0f;
				more->OtherNormal = point.Normal;
				more->OtherBone = point.Bone;
			}
		}
	}
	s_buffers[model] = buffer;
	return buffer;
}

unsigned Add_Bones(const HTreeClass & tree)
{
	if (s_frame != WW3D::Get_Frame_Count()) {
		s_frame = WW3D::Get_Frame_Count();
		s_trees.clear();
		s_bones.clear();
		s_sent = false;
	}
	// The same figure appears in the shadow map and in the picture, but somebody could have moved it in between.
	const int count = tree.Num_Pivots();
	const auto it = s_trees.find(&tree);
	if (it != s_trees.end() && it->second.Count == count) {
		int i = 0;
		while (i < count && !memcmp(&s_bones[it->second.First + i], &tree.Get_Transform(i), sizeof(Matrix3D))) {
			++i;
		}
		if (i == count) {
			return it->second.First;
		}
	}
	const unsigned first = static_cast<unsigned>(s_bones.size());
	for (int i = 0; i < count; ++i) {
		s_bones.push_back(tree.Get_Transform(i));
	}
	s_trees[&tree] = { first, count };
	s_sent = false;
	return first;
}
}

bool SkinGpuClass::Prepare(MeshClass * mesh)
{
	mesh->Set_First_Bone(-1);
	MeshModelClass * model = mesh->Peek_Model();
	if (s_failed && WW3D::Get_Frame_Count() - s_failed_at > 100u) {
		s_failed = false;
	}
	if (s_failed || !mesh->Get_Container() || !model->Get_Flag(MeshGeometryClass::SKIN) || model->Get_Flag(MeshGeometryClass::SORT) ||
		model->Cloth || model->Wave || !DX8Wrapper::Can_Draw_Skins()) {
		return false;
	}
	const HTreeClass * tree = mesh->Get_Container()->Get_HTree();
	if (!tree || (model->SoftJoints && (model->SoftJoints->Bones > tree->Num_Pivots() || static_cast<int>(model->SoftJoints->Points.size()) != model->Get_Vertex_Count())) || !Find_Buffer(model)) {
		return false;
	}
	mesh->Set_First_Bone(static_cast<int>(Add_Bones(*tree)));
	return true;
}

bool SkinGpuClass::Draw(MeshModelClass * model, const Definitive::Graphics::BatchPart * parts, unsigned part_count, const unsigned * first_bones, unsigned count)
{
	DX8VertexBufferClass * buffer = Find_Buffer(model);
	if (buffer && !s_sent) {
		static_assert(sizeof(Matrix3D) == sizeof(Definitive::Graphics::RigidInstanceMatrix));
		s_sent = Definitive::Graphics::setBones(DX8Wrapper::_Get_D3D_Device8(), reinterpret_cast<const Definitive::Graphics::RigidInstanceMatrix *>(s_bones.data()), static_cast<unsigned>(s_bones.size()));
	}
	bool ok = false;
	if (buffer && s_sent) {
		Renderer::Set_Vertex_Buffer(buffer);
		Renderer::Set_Index_Buffer_Index_Offset(0);
		ok = DX8Wrapper::Draw_Skins(parts, part_count, first_bones, count);
	}
	if (!ok) {
		s_failed = true;
		s_failed_at = WW3D::Get_Frame_Count();
	}
	return ok;
}

void SkinGpuClass::Forget(const MeshModelClass * model)
{
	const auto it = s_buffers.find(model);
	if (it != s_buffers.end()) {
		REF_PTR_RELEASE(it->second);
		s_buffers.erase(it);
	}
}

void SkinGpuClass::Shutdown()
{
	for (auto & entry : s_buffers) {
		REF_PTR_RELEASE(entry.second);
	}
	s_buffers.clear();
	s_trees.clear();
	s_bones.clear();
	s_sent = s_failed = false;
}
