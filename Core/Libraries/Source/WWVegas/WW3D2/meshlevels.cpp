// Definitive Edition: coarser versions of a mesh for small sizes on the screen.

#include "meshlevels.h"

#include "camera.h"
#include "GraphicsDriver/GraphicsDriver.h"
#include "WWLib/chunkio.h"
#include "WWMath/sphere.h"
#include "ww3d.h"

#include <algorithm>
#include <cstdlib>

int MeshLevelsStruct::Get_Triangle_Count() const
{
	int count = 0;
	for (const LevelStruct & level : Levels) {
		count += level.Count;
	}
	return count;
}

std::shared_ptr<const MeshLevelsStruct> Load_Mesh_Levels(ChunkLoadClass & cload, int vertex_count, int triangle_count)
{
	std::shared_ptr<MeshLevelsStruct> result = std::make_shared<MeshLevelsStruct>();
	const uint32 bytes = cload.Cur_Chunk_Length();
	const uint8 * data = static_cast<const uint8 *>(cload.Borrow(bytes));
	if (data == nullptr) {
		std::shared_ptr<std::vector<uint8> > copy = std::make_shared<std::vector<uint8> >(bytes);
		if (bytes == 0 || cload.Read(copy->data(), bytes) != bytes) {
			return nullptr;
		}
		data = copy->data();
		result->Copy = copy;
	}
	const size_t numbers = bytes / 4;
	auto number = [data](size_t index) { uint32 value; memcpy(&value, data + index * 4, 4); return value; };
	if (numbers < 2 || number(0) != 1 || number(1) < 1 || number(1) > MeshLevelsStruct::kMaxLevels) {
		return nullptr;
	}
	const uint32 count = number(1);
	size_t at = 2 + count * 4;
	for (uint32 i = 0; i < count; ++i) {
		const size_t head = 2 + i * 4;
		if (head + 4 > numbers || at > numbers || number(head) > (numbers - at) / 4) {
			return nullptr;
		}
		MeshLevelsStruct::LevelStruct level;
		static_assert(sizeof(float) == sizeof(uint32));
		memcpy(&level.Error, data + (head + 2) * 4, sizeof(float));
		if (!(level.Error >= 0.0f) || (i > 0 && level.Error < result->Levels.back().Error)) {
			return nullptr;
		}
		level.Count = static_cast<int>(number(head));
		level.Data = data + at * 4;
		for (int k = 0; k < level.Count; ++k, at += 4) {
			uint32 triangle[4];
			level.Get_Triangle(k, triangle);
			if (triangle[0] >= static_cast<uint32>(vertex_count) || triangle[1] >= static_cast<uint32>(vertex_count) ||
				triangle[2] >= static_cast<uint32>(vertex_count) || triangle[3] >= static_cast<uint32>(triangle_count)) {
				return nullptr;
			}
		}
		result->Levels.push_back(level);
	}
	return at == numbers ? result : nullptr;
}

int Choose_Mesh_Level(const MeshLevelsStruct & levels, float points_per_unit, float tolerance, int present)
{
	if (points_per_unit <= 0.0f || tolerance <= 0.0f) {
		return 0;
	}
	int result = 0;
	for (int i = 0; i < static_cast<int>(levels.Levels.size()); ++i) {
		const float limit = tolerance * (i + 1 <= present ? 1.12f : 0.88f);
		if (levels.Levels[i].Error * points_per_unit < limit) {
			result = i + 1;
		}
	}
	return result;
}

float Get_Points_Per_Unit(const CameraClass & camera, const SphereClass & sphere)
{
	if (const_cast<CameraClass &>(camera).Get_Projection_Type() != CameraClass::PERSPECTIVE) {
		return 0.0f;
	}
	int width = 0, height = 0, bits = 0;
	bool windowed = false;
	WW3D::Get_Render_Target_Resolution(width, height, bits, windowed);
	Vector2 plane_min, plane_max, port_min, port_max;
	camera.Get_View_Plane(plane_min, plane_max);
	camera.Get_Viewport(port_min, port_max);
	const Matrix3D & tm = camera.Get_Transform();
	const float depth = Vector3::Dot_Product(tm.Get_Translation() - sphere.Center, tm.Get_Z_Vector()) - sphere.Radius;	// it looks along -z
	const float size = plane_max.Y - plane_min.Y;
	return size > 0.0f ? height * (port_max.Y - port_min.Y) / (size * std::max(depth, 1.0f)) : 0.0f;
}

float Get_Level_Tolerance()
{
	static const float tolerance = [] {
		const char * text = getenv("DEFINITIVE_LEVELS");
		return 0.7f * (text ? static_cast<float>(atof(text)) : 1.0f);
	}();
	return Definitive::Graphics::isComparingFullModels() ? 0.0f : tolerance;
}
