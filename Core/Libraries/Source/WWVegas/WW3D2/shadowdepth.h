// Definitive Edition: draws objects into the shadow map, only their distance from the sun counts.
#pragma once

#include "WWLib/always.h"
#include "WWMath/matrix3d.h"
#include "WWMath/sphere.h"

#include "GraphicsDriver/GraphicsDriver.h"

#include <vector>

class DX8FVFCategoryContainer;
class DX8PolygonRendererClass;
class MeshClass;
class RenderObjClass;
class TextureClass;

class ShadowDepthClass
{
public:
	/// The camera looks along its -z axis like all cameras of W3D; the map reaches from -half_size to half_size.
	/// points: size of the map
	void		Begin(const Matrix3D & sun_camera, float half_size, int points);
	/// What can be seen. Only objects count whose shadow can fall into it. Call after Begin().
	void		Set_Visible(const Vector3 * points, int count);
	void		Add(RenderObjClass * object);
	/// A mesh that throws a shadow even if its picture has soft edges. place: null if it stands where its own transformation says.
	void		Add_Tree(MeshClass * mesh, const Matrix3D * place);
	/// Parts of rigid meshes that are not outside, already sorted by container, texture with holes and strips. The places have to exist until Render().
	void		Add_Solid(DX8PolygonRendererClass * renderer, DX8FVFCategoryContainer * container, TextureClass * holes, const Matrix3D * place) { Solid.push_back({ renderer, container, holes, place }); }
	bool		Is_Outside(const SphereClass & sphere) const;
	/// Changes the transformations and most render states. Returns the number of drawn triangles.
	unsigned	Render(float depth_range);

	/// The figures of the shadow map are the same as those of the picture, the bones have to be applied only once.
	static bool	Find_Deformed(const MeshClass * mesh, int count, const Vector3 ** positions, const Vector3 ** normals);
	static void	Forget_Deformed();

private:
	struct PartStruct
	{
		DX8PolygonRendererClass *	Renderer;
		TextureClass *					Texture;		// only where holes are cut out by the alpha test
		MeshClass *						Mesh;
		int								BaseVertex;	// only for skins
		int								Level;		// see meshlevels.h
		int								Place = -1;	// number in Places, -1: the transformation of the mesh
	};

	void		Add_Mesh(MeshClass * mesh, bool always = false, const Matrix3D * place = nullptr);
	const Matrix3D &	Place_Of(const PartStruct & part) const;
	struct SolidStruct
	{
		DX8PolygonRendererClass *	Renderer;
		DX8FVFCategoryContainer *	Container;
		TextureClass *					Texture;
		const Matrix3D *				Place;
	};

	void		Render_Part(const PartStruct & part);
	bool		Draw_Batch(bool strip);
	unsigned	Render_Rigid();
	unsigned	Render_Solid();
	unsigned	Render_Skins();
	unsigned	Render_Gpu_Skins();
	void		Set_Part_Texture(TextureClass * texture);

	Matrix3D							SunCamera;
	float								HalfSize = 0.0f;
	float								UnitSize = 0.0f;	// of the world in points of the map
	std::vector<Vector3>			Outline;			// of the visible part, convex: normal x and y, distance
	std::vector<PartStruct>		Rigid;
	std::vector<PartStruct>		Skins;
	std::vector<SolidStruct>	Solid;
	std::vector<Matrix3D>		Transforms;
	std::vector<Matrix3D>		Places;
	std::vector<unsigned>		FirstBones;
	std::vector<Definitive::Graphics::BatchPart>	Batch;
	bool								StateKnown = false;
	TextureClass *					LastTexture = nullptr;
};
