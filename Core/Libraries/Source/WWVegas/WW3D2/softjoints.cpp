// Definitive Edition: points of a skin that follow two bones, see softjoints.h.

#include "softjoints.h"

#include "WWLib/chunkio.h"
#include "WW3D2/htree.h"
#include "WWMath/matrix3d.h"

#include <algorithm>

void SoftJointsStruct::Apply(Vector3 * positions, Vector3 * normals, int count, const HTreeClass & tree) const
{
	if (count > static_cast<int>(Points.size()) || Bones > tree.Num_Pivots()) {
		return;
	}
	for (int i = 0; i < count; ++i) {
		const PointStruct & point = Points[i];
		if (point.Share == 0) {
			continue;
		}
		const float share = point.Share / 65535.0f;
		const Matrix3D & tm = tree.Get_Transform(point.Bone);
		Vector3 other;
		Matrix3D::Transform_Vector(tm, point.Position, &other);
		positions[i] += (other - positions[i]) * share;
		if (normals) {
			Matrix3D::Rotate_Vector(tm, point.Normal, &other);
			normals[i] += (other - normals[i]) * share;
			normals[i].Normalize();
		}
	}
}

std::shared_ptr<const SoftJointsStruct> Load_Soft_Joints(ChunkLoadClass & cload, int vertex_count)
{
	static_assert(sizeof(SoftJointsStruct::PointStruct) == 28);
	const uint32 bytes = static_cast<uint32>(vertex_count) * 28u;
	if (vertex_count <= 0 || cload.Cur_Chunk_Length() != bytes) {
		return nullptr;
	}
	std::shared_ptr<SoftJointsStruct> result = std::make_shared<SoftJointsStruct>();
	result->Points.resize(vertex_count);
	if (cload.Read(result->Points.data(), bytes) != bytes) {
		return nullptr;
	}
	result->Bones = 0;
	for (const SoftJointsStruct::PointStruct & point : result->Points) {
		result->Bones = std::max(result->Bones, point.Bone + 1);
	}
	return result;
}
