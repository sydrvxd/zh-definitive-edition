// Definitive Edition: coarser versions of a mesh for small sizes on the screen. They use the vertices of the full mesh, so
// bones, boxes, collision, shadow volumes and everything else of the game see the full mesh only.
//
// Chunk 0x0000F0D1 inside of a mesh, little endian: uint32 version (1), uint32 levels (1 to 4, from fine to coarse, without the
// full one), for every level uint32 triangles, uint32 vertices (highest used + 1), float32 error (largest distance from the full
// surface in units of the model), uint32 0; then the triangles of all levels, each uint32 a, b, c, like (a triangle of the full
// mesh with the same texture, material and shader).
#pragma once

#include "meshgeometry.h"

#include <cstring>
#include <memory>
#include <vector>

class CameraClass;
class ChunkLoadClass;

struct MeshLevelsStruct
{
	static constexpr unsigned kChunk = 0x0000F0D1;
	static constexpr unsigned kMaxLevels = 4;

	struct LevelStruct
	{
		float					Error;
		int					Count;	// of the triangles
		const uint8 *		Data;		// as in the file: the three points of a triangle and the one it looks like

		void					Get_Triangle(int index, uint32 (&triangle)[4]) const	{ memcpy(triangle, Data + index * sizeof(triangle), sizeof(triangle)); }
	};
	std::vector<LevelStruct>	Levels;
	std::shared_ptr<const std::vector<uint8> >	Copy;	// what Data points to, if it does not lie in a mapped archive

	int		Get_Triangle_Count() const;	// of all levels together
};

/// Returns nothing if the chunk does not fit to the mesh.
std::shared_ptr<const MeshLevelsStruct> Load_Mesh_Levels(ChunkLoadClass & cload, int vertex_count, int triangle_count);

/// The coarsest level whose error is too small to be seen, 0 = the full mesh. points_per_unit: how many points a unit of the
/// model covers, tolerance: how many points the error may have. The present level keeps a little longer than it would get chosen,
/// so nothing flickers at the limit.
int Choose_Mesh_Level(const MeshLevelsStruct & levels, float points_per_unit, float tolerance, int present);

/// How many points of the screen a unit covers at the near side of the sphere, 0 = unknown.
float Get_Points_Per_Unit(const CameraClass & camera, const SphereClass & sphere);

/// Points of the screen that the surface may be wrong by. DEFINITIVE_LEVELS=<factor> changes it for tests, 0 = always the full mesh.
float Get_Level_Tolerance();
