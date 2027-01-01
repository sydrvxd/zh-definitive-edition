/*
**	Definitive Edition: figures that are thrown by explosions.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, either version 3 of the
**	License, or (at your option) any later version. See LICENSE.md.
*/

#include "W3DDevice/GameClient/W3DFigures.h"

#include "GameClient/ClientRandomValue.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Object.h"
#include "WW3D2/htree.h"
#include "WW3D2/rendobj.h"
#include "WWMath/quat.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace Definitive::Physics;

namespace
{

constexpr UnsignedInt FIRST_GROUP = 0x40000000u;	// other numbers than those of debris
constexpr double REST = 0.6;		// seconds until the bodies of a figure that lies still are given back
constexpr double LONGEST = 8.0;

enum { PELVIS, CHEST, HEAD, ARM_L, ARM_R, HAND_L, HAND_R, LEG_L, LEG_R, FOOT_L, FOOT_R, WEAPON, PARTS };
static_assert(PARTS == W3DFigures::MOST_PARTS);

struct Limb
{
	Int parent;
	const char *bone, *end;	///< names after that of the figure, the longer ones are cut off in some skeletons
	Real width;							///< in relation to the height of the figure
	Real swing, twist, stiff;
};
constexpr Limb LIMBS[PARTS] = {
	{ -1, nullptr, "spine", 0.085f, 0.0f, 0.0f, 0.0f },
	{ PELVIS, "spine", "head", 0.090f, 0.45f, 0.35f, 1.5f },
	{ CHEST, "head", nullptr, 0.070f, 0.55f, 0.50f, 0.8f },
	{ CHEST, " l uppe", " l hand", 0.038f, 1.30f, 0.90f, 0.25f },
	{ CHEST, " r uppe", " r hand", 0.038f, 1.30f, 0.90f, 0.25f },
	{ ARM_L, " l fore", " l hand", 0.034f, 0.90f, 0.30f, 0.12f },
	{ ARM_R, " r fore", " r hand", 0.034f, 0.90f, 0.30f, 0.12f },
	{ PELVIS, " l thig", " l foot", 0.050f, 0.85f, 0.35f, 0.4f },
	{ PELVIS, " r thig", " r foot", 0.050f, 0.85f, 0.35f, 0.4f },
	{ LEG_L, " l calf", " l foot", 0.042f, 0.80f, 0.15f, 0.15f },
	{ LEG_R, " r calf", " r foot", 0.042f, 0.80f, 0.15f, 0.15f },
	{ -1, nullptr, nullptr, 0.018f, 0.0f, 0.0f, 0.0f }, // falls out of the hands
};

Bool contains(const char *text, const char *what)
{
	for (; *text; ++text)
	{
		size_t i = 0;
		while (what[i] && tolower(static_cast<unsigned char>(text[i])) == what[i])
			++i;
		if (!what[i])
			return TRUE;
	}
	return FALSE;
}

Int boneOf(const HTreeClass &tree, const char *name, Bool last = FALSE)
{
	Int found = -1;
	for (Int i = 1; i < tree.Num_Pivots(); ++i)
		if (contains(tree.Get_Bone_Name(i), name))
		{
			found = i;
			if (!last)
				break;
		}
	return found;
}

inline Vec toVec(const Vector3 &v) { return { v.X, v.Y, v.Z }; }

Matrix3D product(const Matrix3D &a, const Matrix3D &b)
{
	Matrix3D c;
	Matrix3D::Multiply(a, b, &c);
	return c;
}

Vector3 moved(const Matrix3D &m, const Vector3 &v)
{
	Vector3 result;
	Matrix3D::Transform_Vector(m, v, &result);
	return result;
}

Matrix3D inverse(const Matrix3D &m)
{
	Matrix3D c;
	m.Get_Orthogonal_Inverse(c);
	return c;
}

Bool isRigid(const Matrix3D &m)
{
	for (Int i = 0; i < 3; ++i)
	{
		const Vector4 &row = m[i];
		const Real length = row.X * row.X + row.Y * row.Y + row.Z * row.Z;
		if (!(length > 0.98f && length < 1.02f))
			return FALSE;
	}
	return TRUE;
}

/// Points around a limb, in its own axes
void hullAround(std::vector<Real> &points, const Vector3 &from, const Vector3 &to, Real width)
{
	Vector3 along = to - from;
	if (along.Length() < 0.01f)
		along = Vector3(0, 0, 1);
	along.Normalize();
	Vector3 side = fabsf(along.X) < 0.7f ? Vector3(1, 0, 0) : Vector3(0, 1, 0), up;
	Vector3::Cross_Product(along, side, &up);
	up.Normalize();
	Vector3::Cross_Product(up, along, &side);
	for (Int end = 0; end < 2; ++end)
	{
		const Vector3 middle = end ? to : from;
		for (Int i = 0; i < 6; ++i)
		{
			const Vector3 p = middle + side * (width * cosf(i * PI / 3)) + up * (width * sinf(i * PI / 3));
			points.insert(points.end(), { p.X, p.Y, p.Z });
		}
		const Vector3 tip = middle + along * (end ? 0.6f * width : -0.6f * width);
		points.insert(points.end(), { tip.X, tip.Y, tip.Z });
	}
}

}

/// Puts the bones under our control. The pose without animation is the same for every model with this skeleton.
Bool W3DFigures::bind(Figure &figure, RenderObjClass *model)
{
	const HTreeClass *tree = model->Get_HTree();
	if (tree == nullptr || tree->Num_Pivots() != static_cast<Int>(figure.partOfBone.size()))
		return FALSE;
	model->Set_Animation();
	const Int count = tree->Num_Pivots();
	for (Int i = 0; i < count; ++i)
		if (model->Is_Bone_Captured(i))
			model->Release_Bone(i);
	std::vector<Matrix3D> base(count);
	for (Int i = 0; i < count; ++i)
		base[i] = model->Get_Bone_Transform(i);
	figure.onParent.resize(count);
	for (Int i = 1; i < count; ++i)
	{
		figure.onParent[i] = product(inverse(base[tree->Get_Parent_Index(i)]), base[i]);
		model->Capture_Bone(i);
	}
	// The animation of the shooting soldier hides the fire at the barrel again, now nobody does that. (mesh MUZZLEFX01 of all soldiers)
	for (Int i = 0; i < model->Get_Num_Sub_Objects(); ++i)
		if (RenderObjClass *part = model->Get_Sub_Object(i))
		{
			const char *name = strrchr(part->Get_Name(), '.');
			if (contains(name != nullptr ? name : part->Get_Name(), "muzzle"))
				part->Set_Hidden(TRUE);
			part->Release_Ref();
		}
	return TRUE;
}

Bool W3DFigures::start(Figure &figure, const Drawable *draw, RenderObjClass *model, PhysicsWorld &world, double time)
{
	const Object *object = draw->getObject();
	const PhysicsBehavior *flight = object->getPhysics();
	const HTreeClass *tree = model->Get_HTree();
	if (m_moving >= MOST_FIGURES || flight == nullptr || tree == nullptr || !object->isAboveTerrain() || !isRigid(model->Get_Transform()))
		return FALSE;
	const Int count = tree->Num_Pivots();

	std::vector<Matrix3D> bones(count);
	figure.visible.resize(count);
	for (Int i = 0; i < count; ++i)
	{
		bones[i] = model->Get_Bone_Transform(i);
		figure.visible[i] = tree->Get_Visibility(i);
	}

	Int boneOfPart[PARTS];
	boneOfPart[WEAPON] = -1;
	for (Int p = 1; p < WEAPON; ++p)
		boneOfPart[p] = boneOf(*tree, LIMBS[p].bone, p == CHEST);
	for (const Int p : { CHEST, HEAD, ARM_L, ARM_R, LEG_L, LEG_R })
		if (boneOfPart[p] < 0)
			return FALSE;
	boneOfPart[PELVIS] = tree->Get_Parent_Index(boneOfPart[LEG_L]);
	const Int feet = boneOf(*tree, " l foot");
	if (boneOfPart[PELVIS] <= 0 || feet < 0)
		return FALSE;
	const auto place = [&](Int bone) { return bones[bone].Get_Translation(); };
	const Real height = 1.15f * ((place(boneOfPart[HEAD]) - place(boneOfPart[PELVIS])).Length() + (place(boneOfPart[LEG_L]) - place(feet)).Length());
	if (!(height > 2.0f && height < 60.0f))
		return FALSE;

	// Each bone belongs to the part of its nearest ancestor. A weapon has bones of its own, the end of its barrel shows how long it is.
	const auto isWeapon = [&](Int bone) { return contains(tree->Get_Bone_Name(bone), "gun") || contains(tree->Get_Bone_Name(bone), "ak47") || contains(tree->Get_Bone_Name(bone), "muzzle"); };
	Int barrel = -1, weapons = 0;
	for (Int i = 1; i < count; ++i)
	{
		const Int parent = tree->Get_Parent_Index(i);
		if (contains(tree->Get_Bone_Name(i), "muzzle") && parent > 0 && isWeapon(parent) && figure.visible[parent])
		{
			const Real length = (place(i) - place(parent)).Length();
			if (length > 0.05f * height && length < 1.2f * height && parent != boneOfPart[WEAPON])
			{
				if (++weapons > 1)
					break;
				barrel = i;
				boneOfPart[WEAPON] = parent;
			}
		}
	}
	// The animations do not hide the weapon of the thrown, they put it 2000 units away. It falls out of the hand instead, if it is known which one it is.
	const auto isAway = [&](Int bone) { return (place(bone) - place(boneOfPart[CHEST])).Length() > 2.0f * height; };
	if (weapons == 1 && isAway(boneOfPart[WEAPON]))
	{
		const Int gun = boneOfPart[WEAPON];
		const Matrix3D way = product(bones[boneOfPart[HAND_R] >= 0 ? boneOfPart[HAND_R] : boneOfPart[ARM_R]], inverse(bones[gun]));
		const Vector3 was = place(gun);
		for (Int i = 1; i < count; ++i)
		{
			Bool along = tree->Get_Parent_Index(i) == 0 && (place(i) - was).Length() < 0.4f * height; // the magazine of some hangs on the root
			for (Int bone = i; bone > 0 && !along; bone = tree->Get_Parent_Index(bone))
				along = bone == gun;
			if (along)
				bones[i] = product(way, bones[i]);
		}
	}
	else if (weapons > 1)
		boneOfPart[WEAPON] = -1;
	for (Int i = 1; i < count; ++i)
		if (isAway(i))
			figure.visible[i] = FALSE;
	figure.partOfBone.assign(count, -1);
	for (Int p = 0; p < PARTS; ++p)
		if (boneOfPart[p] >= 0)
			figure.partOfBone[boneOfPart[p]] = p;
	for (Int i = 1; i < count; ++i)
	{
		for (Int bone = i; bone > 0 && figure.partOfBone[i] < 0; bone = tree->Get_Parent_Index(bone))
			figure.partOfBone[i] = figure.partOfBone[bone];
		if (figure.partOfBone[i] >= 0)
			continue;
		// Magazines, rucksacks and bags of some figures hang on the root, they belong to what is near.
		const auto near_ = [&](Int part) { return (place(i) - place(boneOfPart[part])).Length(); };
		if (boneOfPart[WEAPON] >= 0 && near_(WEAPON) < 0.25f * height)
			figure.partOfBone[i] = WEAPON;
		else if (isWeapon(i))
			figure.partOfBone[i] = boneOfPart[HAND_R] >= 0 ? HAND_R : ARM_R;
		else
			figure.partOfBone[i] = near_(CHEST) < near_(PELVIS) ? CHEST : PELVIS;
	}

	const Coord3D speed = flight->getPictureVelocity();
	figure.velocity = Vector3(speed.x, speed.y, speed.z) * static_cast<Real>(LOGICFRAMES_PER_SECOND);
	// The explosion turns it over backwards or forwards.
	Vector3 spin(-figure.velocity.Y, figure.velocity.X, 0.0f);
	if (spin.Length() > 0.1f)
		spin.Normalize();
	spin *= GameClientRandomValueReal(1.5f, 4.5f) * (GameClientRandomValue(0, 2) == 0 ? -1.0f : 1.0f);
	spin.Z = GameClientRandomValueReal(-2.0f, 2.0f);
	const Vector3 centre = place(boneOfPart[CHEST]);

	const UnsignedInt group = FIRST_GROUP + ++m_group;
	figure.parts.resize(PARTS);
	for (Int p = 0; p < PARTS; ++p)
	{
		if (boneOfPart[p] < 0)
			continue;
		Part &part = figure.parts[p];
		part.start = part.now = bones[boneOfPart[p]];
		const Limb &limb = LIMBS[p];
		const Real width = limb.width * height;
		Vector3 from = place(boneOfPart[p]), to;
		if (p == WEAPON)
		{
			to = place(barrel);
			from -= (to - from) * 0.4f;
		}
		else if (p == HEAD)
		{
			Vector3 up = from - place(boneOfPart[CHEST]);
			up.Normalize();
			from += up * (0.5f * width);
			to = from + up * (0.9f * width);
		}
		else
		{
			// up to the next part of the same limb if there is one
			Int end = boneOf(*tree, limb.end, p == PELVIS);
			for (Int next = p + 1; next < PARTS; ++next)
				if (p >= ARM_L && LIMBS[next].parent == p && boneOfPart[next] >= 0)
					end = boneOfPart[next];
			to = end >= 0 ? place(end) : from + Vector3(0, 0, -0.2f * height);
			if (p == PELVIS)
				from = (place(boneOfPart[LEG_L]) + place(boneOfPart[LEG_R])) * 0.5f;
		}
		const Matrix3D back = inverse(part.start);
		std::vector<Real> points;
		if (p == PELVIS || p == CHEST) // broader than deep
		{
			Vector3 side = p == PELVIS ? place(boneOfPart[LEG_L]) - place(boneOfPart[LEG_R]) : place(boneOfPart[ARM_L]) - place(boneOfPart[ARM_R]);
			if (side.Length() > 0.01f)
				side.Normalize();
			side *= 0.55f * width;
			hullAround(points, moved(back, from + side), moved(back, to + side), width);
			hullAround(points, moved(back, from - side), moved(back, to - side), width);
		}
		else
			hullAround(points, moved(back, from), moved(back, to), width);

		PieceDesc desc;
		desc.shape = world.makeHull(points.data(), static_cast<int>(points.size() / 3));
		const Quaternion q = Build_Quaternion(part.start);
		desc.pose.position = toVec(part.start.Get_Translation());
		desc.pose.rotation = { q.X, q.Y, q.Z, q.W };
		Vector3 around;
		Vector3::Cross_Product(spin, part.start.Get_Translation() - centre, &around);
		desc.velocity = toVec(figure.velocity + around);
		desc.spin = toVec(spin);
		desc.material = p == WEAPON ? Material::Metal : Material::Flesh;
		desc.time = time;
		desc.freshTime = 0.2f;
		desc.group = group;
		part.body = world.addPiece(desc);
		if (part.body == 0)
		{
			dropBodies(figure, world);
			figure.parts.clear();
			return FALSE;
		}
		if (limb.parent >= 0)
		{
			const Matrix3D parent = inverse(figure.parts[limb.parent].start);
			const Vector3 at = place(boneOfPart[p]);
			Vector3 along = to - at, side;
			if (along.Length() < 0.01f)
				along = Vector3(0, 0, 1);
			along.Normalize();
			Vector3::Cross_Product(along, fabsf(along.X) < 0.7f ? Vector3(1, 0, 0) : Vector3(0, 1, 0), &side);
			side.Normalize();
			JointDesc joint;
			joint.anchorA = toVec(moved(parent, at));
			joint.anchorB = toVec(moved(back, at));
			joint.alongA = toVec(parent.Rotate_Vector(along));
			joint.alongB = toVec(back.Rotate_Vector(along));
			joint.sideA = toVec(parent.Rotate_Vector(side));
			joint.sideB = toVec(back.Rotate_Vector(side));
			joint.swing = limb.swing;
			joint.twist = limb.twist;
			joint.stiff = limb.stiff;
			world.join(figure.parts[limb.parent].body, part.body, joint);
		}
	}

	figure.onPart.resize(count);
	for (Int i = 1; i < count; ++i)
		figure.onPart[i] = product(inverse(figure.parts[figure.partOfBone[i]].start), bones[i]);
	figure.root = product(inverse(figure.parts[PELVIS].start), model->Get_Transform());
	figure.started = time;
	figure.counted = TRUE;
	++m_moving;
	++m_thrown;
	if (bind(figure, model))
		return TRUE;
	dropBodies(figure, world);
	figure.parts.clear();
	return FALSE;
}

void W3DFigures::dropBodies(Figure &figure, PhysicsWorld &world)
{
	for (Part &part : figure.parts)
		if (part.body != 0)
		{
			world.remove(part.body);
			part.body = 0;
		}
	if (figure.counted)
		--m_moving;
	figure.counted = FALSE;
}

void W3DFigures::show(const Drawable *draw, RenderObjClass *model, PhysicsWorld &world, double time)
{
	const Object *object = draw->getObject();
	if (object == nullptr || model == nullptr || time < 0.0)
		return;
	const ModelConditionFlags &state = draw->getModelConditionFlags();
	auto found = m_figures.find(draw->getID());
	if (found == m_figures.end())
	{
		if (!state.test(MODELCONDITION_EXPLODED_FLAILING))
			return;
		found = m_figures.emplace(draw->getID(), Figure()).first;
		start(found->second, draw, model, world, time);
	}
	Figure &figure = found->second;
	if (figure.parts.empty())
		return;
	if (state.test(MODELCONDITION_PARACHUTING)) // hangs in a tree, the match shows it there
	{
		for (Int i = 1; i < static_cast<Int>(figure.partOfBone.size()); ++i)
			if (model->Is_Bone_Captured(i))
				model->Release_Bone(i);
		dropBodies(figure, world);
		figure.parts.clear();
		return;
	}
	// A new state can bring a new model, often at the same address. Its bones are free.
	if (!model->Is_Bone_Captured(1) && !bind(figure, model))
	{
		dropBodies(figure, world);
		figure.parts.clear();
		return;
	}
	if (model->Peek_Animation() != nullptr)
		model->Set_Animation();

	Bool still = TRUE;
	const Real early = static_cast<Real>(std::min(time - figure.started, 0.2));
	for (Part &part : figure.parts)
	{
		if (part.body == 0)
			continue;
		Pose pose;
		if (world.pose(part.body, pose))
		{
			part.now.Set(Quaternion(pose.rotation.x, pose.rotation.y, pose.rotation.z, pose.rotation.w), Vector3(pose.position.x, pose.position.y, pose.position.z));
			still = still && world.sleeps(part.body);
		}
		else // the first step is still being computed
		{
			part.now = part.start;
			part.now.Set_Translation(part.start.Get_Translation() + figure.velocity * early);
			still = FALSE;
		}
	}
	if (!still)
		figure.resting = -1.0;
	else if (figure.resting < 0.0)
		figure.resting = time;
	if ((figure.resting >= 0.0 && time - figure.resting > REST) || time - figure.started > LONGEST)
		dropBodies(figure, world);

	// The match lets it sink into the ground after some seconds. It is only looked at when a step of the match is complete.
	if (const UnsignedInt frame = TheGameLogic->getFrame(); frame != figure.frame)
	{
		figure.frame = frame;
		const Real z = object->getPosition()->z;
		if (!figure.sinks && object->isDisabledByType(DISABLED_HELD))
		{
			figure.ground = z;
			figure.sinks = TRUE;
		}
		figure.down = figure.sinks ? std::min(z - figure.ground, 0.0f) : 0.0f;
	}
	const Vector3 down(0.0f, 0.0f, figure.down);

	std::vector<Matrix3D> bones(figure.partOfBone.size());
	bones[0] = product(figure.parts[PELVIS].now, figure.root);
	bones[0].Set_Translation(bones[0].Get_Translation() + down);
	model->Set_Transform(bones[0]);
	const HTreeClass *tree = model->Get_HTree();
	for (Int i = 1; i < static_cast<Int>(bones.size()); ++i)
	{
		bones[i] = product(figure.parts[figure.partOfBone[i]].now, figure.onPart[i]);
		bones[i].Set_Translation(bones[i].Get_Translation() + (figure.visible[i] ? down : Vector3(0.0f, 0.0f, -2000.0f)));
		model->Control_Bone(i, product(inverse(product(bones[tree->Get_Parent_Index(i)], figure.onParent[i])), bones[i]));
	}
}

void W3DFigures::clean(PhysicsWorld &world)
{
	for (auto it = m_figures.begin(); it != m_figures.end();)
	{
		if (TheGameClient->findDrawableByID(it->first) != nullptr)
		{
			++it;
			continue;
		}
		dropBodies(it->second, world);
		it = m_figures.erase(it);
	}
}
