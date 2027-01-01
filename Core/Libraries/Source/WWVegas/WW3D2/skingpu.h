// Definitive Edition: figures whose vertices the graphics card moves with their bones. The vertices of a model lie in a
// buffer that never changes, only the bones are sent for every picture. The same buffers serve the picture and the shadow map.
#pragma once

namespace Definitive { namespace Graphics { struct BatchPart; } }

class MeshClass;
class MeshModelClass;

class SkinGpuClass
{
public:
	/// Decides who moves the vertices of this mesh in this picture. If it is the graphics card, the mesh knows its first bone
	/// afterwards. Cloth, transparent triangles that have to be sorted and old drivers remain with the processor.
	static bool		Prepare(MeshClass * mesh);
	/// The index buffer has to be set and the world matrix has to be the identity. Changes the vertex buffer.
	static bool		Draw(MeshModelClass * model, const Definitive::Graphics::BatchPart * parts, unsigned part_count, const unsigned * first_bones, unsigned count);
	/// The model has changed or disappears.
	static void		Forget(const MeshModelClass * model);
	static void		Shutdown();
};
