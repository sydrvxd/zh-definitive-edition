// Definitive Edition: points of a skin that follow a second bone too, so elbows, knees and nets bend softly instead of breaking
// at the border between two bones. The first bone of a point is the one of the original format (chunk 0x0E).
//
// Chunk 0x0000F0D2 inside of a mesh, little endian, for every point of the mesh in the same order: uint16 second bone, uint16 share
// of the second bone (0 to 65535, 0 = the point follows only the first one), float32 x, y, z of the point seen from the second bone,
// float32 x, y, z of its normal seen from the second bone.
#pragma once

#include "WWLib/always.h"
#include "WWMath/vector3.h"

#include <memory>
#include <vector>

class ChunkLoadClass;
class HTreeClass;

struct SoftJointsStruct
{
	static constexpr unsigned kChunk = 0x0000F0D2;

	struct PointStruct
	{
		uint16	Bone;
		uint16	Share;
		Vector3	Position;
		Vector3	Normal;
	};
	std::vector<PointStruct>	Points;
	int								Bones;	// highest second bone + 1

	/// Pulls points that the first bone has already moved towards the place of the second one. normals may be null.
	void Apply(Vector3 * positions, Vector3 * normals, int count, const HTreeClass & tree) const;
};

/// Returns nothing if the chunk does not fit to the mesh.
std::shared_ptr<const SoftJointsStruct> Load_Soft_Joints(ChunkLoadClass & cload, int vertex_count);
