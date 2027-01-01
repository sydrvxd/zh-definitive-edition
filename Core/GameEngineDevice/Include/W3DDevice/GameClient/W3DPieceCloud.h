// Definitive Edition: all loose pieces of the picture physics are one object of the scene.
// Hundreds of small objects would each go through the scene, the lights, the mesh renderer and the shadow map; here they are
// sorted out together, and what has the same material is drawn with one call.

#pragma once

#include "WW3D2/dx8renderer.h"
#include "WW3D2/rendobj.h"

#include <memory>
#include <vector>

class ShadowDepthClass;

class W3DPieceCloud : public RenderObjClass
{
public:
	virtual ~W3DPieceCloud() override;

	/// The model leaves the scene if it was in it. It must not change its shape any more. The caller keeps it alive until remove().
	struct Entry;
	Entry *add(RenderObjClass *model);
	void remove(Entry *entry);
	Int count() const { return static_cast<Int>(m_entries.size()); }

	/// Instead of Set_Transform() and Set_Hidden() of the model.
	void move(Entry *entry, const Matrix3D &place);
	void hide(Entry *entry, Bool hidden);
	/// This model has a shadow of the original kind already.
	void setNoCaster(Entry *entry);

	void collectCasters(ShadowDepthClass &depth) const;
	double msRender = 0.0;			///< of all pictures since the start
	UnsignedInt singles = 0;		///< parts that had to be drawn one by one
	mutable double msCasters = 0.0;

	virtual RenderObjClass *Clone() const override { return nullptr; }
	virtual int Class_ID() const override { return CLASSID_UNKNOWN; }
	virtual void Render(RenderInfoClass &rinfo) override;
	virtual void Get_Obj_Space_Bounding_Sphere(SphereClass &sphere) const override;
	virtual void Get_Obj_Space_Bounding_Box(AABoxClass &box) const override;

	struct Mesh
	{
		MeshClass *mesh;
		Matrix3D inside;								///< place in the model
		Matrix3D place;								///< is not kept up if all meshes have the place of the model
	};
	struct Entry
	{
		RenderObjClass *model = nullptr;
		Int index = 0;									///< its place in the list
		Matrix3D place;
		Real radius = 1.0f;							///< around its origin
		Bool caster = TRUE, hidden = FALSE;
		Bool whole = FALSE;							///< all meshes have the place of the model
		mutable Bool seen = FALSE;
		Bool gone = FALSE;
		std::vector<Mesh> meshes;					///< are drawn together with those of other pieces
		std::vector<RenderObjClass *> others;	///< are drawn one by one
	};

private:
	struct Part
	{
		DX8MeshRendererClass::SolidPart solid;
		const Entry *entry;
	};
	void collect(const Entry &entry);
	void sort() const;

	std::vector<std::unique_ptr<Entry>> m_entries;
	mutable std::vector<std::unique_ptr<Entry>> m_gone;	///< their parts leave the list all at once in sort()
	mutable std::vector<Part> m_parts;			///< of all meshes, always sorted by material
	mutable std::size_t m_sorted = 0;				///< so many at the beginning are in order
	mutable UnsignedInt m_generation = 0;
};

extern W3DPieceCloud *TheW3DPieceCloud;	///< exists as long as the picture physics
