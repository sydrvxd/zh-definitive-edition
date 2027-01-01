/*
**	Definitive Edition: Smooth flags, banners and tarps.
**
**	The original flags are chains of flat, rigid panels that hang on each other like doors. All panels of a chain are drawn as
**	one curved cloth here: the curve runs through the joints of the original animation. Flags and banners also get the wave of the
**	new models (clothWave() in D3D11SceneLight.cpp): it runs over the whole chain, from the fixed edge where nothing moves to the
**	free end. Only the picture changes, the bones are not touched.
*/
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "GraphicsDriver/SceneShared.h"
#include "WWMath/matrix3d.h"
#include "WWMath/vector2.h"
#include "WWMath/vector3.h"
#include "htree.h"
#include "wave.h"

struct ClothStruct
{
	struct Node
	{
		int Bone;             // -1: there is no panel at this side
		Vector3 Point[2];     // both ends of the edge, relative to the bone
	};
	struct Vertex
	{
		Vector2 Place;        // in the panel, x runs away from the pole
		float Above;          // distance from the surface between the edges, tarps are arched
		Vector3 Normal;       // relative to the directions along, across and upright of that surface
	};
	Node Nodes[4];            // edge before this panel, start, end, edge after it
	int Index, Count;         // number of this panel in its chain
	int Root;                 // bone of the first panel, the same for the whole chain
	float Length;             // of one panel, average of the chain
	float Wave;               // strength of the additional wave, 0 = none
	std::vector<Vertex> Verts;

	void Scale(const Vector3 & sc)
	{
		for (int n = 0; n < 4; ++n)
			for (int i = 0; i < 2; ++i)
				Nodes[n].Point[i].Scale(sc);
		for (size_t i = 0; i < Verts.size(); ++i)
			Verts[i].Above *= sc.X;
		Length *= sc.X;
	}

	/// The three directions of a surface: along, across, upright.
	static void Frame(const Vector3 & du, const Vector3 & dv, Vector3 frame[3])
	{
		Vector3::Cross_Product(du, dv, &frame[2]);
		frame[2].Normalize();
		frame[0] = du;
		frame[0].Normalize();
		Vector3::Cross_Product(frame[2], frame[0], &frame[1]);
	}

	void Deform(const HTreeClass & tree, Vector3 * verts, Vector3 * normals) const
	{
		Vector3 start[2], end[2], tangent0[2], tangent1[2];
		for (int i = 0; i < 2; ++i)
		{
			Vector3 p[4];
			for (int n = 0; n < 4; ++n)
				if (Nodes[n].Bone >= 0)
					Matrix3D::Transform_Vector(tree.Get_Transform(Nodes[n].Bone), Nodes[n].Point[i], &p[n]);
			if (Nodes[0].Bone < 0) p[0] = p[1] * 2.0f - p[2];
			if (Nodes[3].Bone < 0) p[3] = p[2] * 2.0f - p[1];
			start[i] = p[1];
			end[i] = p[2];
			const Vector3 before = p[1] - p[0], own = p[2] - p[1], after = p[3] - p[2];
			const float lb = std::max(before.Length(), 0.001f), lo = std::max(own.Length(), 0.001f), la = std::max(after.Length(), 0.001f);
			tangent0[i] = (before * (lo / lb) + own * (lb / lo)) * (lo / (lb + lo));
			tangent1[i] = (own * (la / lo) + after * (lo / la)) * (lo / (lo + la));
		}
		const Vector3 root = tree.Get_Transform(0).Get_Translation();
		const float offset = root.X * 0.37f + root.Y * 0.23f + 1.7f * (float)Root; // no two flags in step
		const float t = Definitive::Graphics::currentWind().seconds;
		const float gust = 0.72f + 0.2f * std::sin(0.43f * t + offset) + 0.08f * std::sin(1.13f * t + 2.3f * offset);
		const float strength = Wave > 0.0f ? 0.115f * Length * (float)Count * Wave * Wind_On_Cloth(root) * gust : 0.0f;

		for (size_t i = 0; i < Verts.size(); ++i)
		{
			const float u = Verts[i].Place.X, v = Verts[i].Place.Y, u2 = u * u, u3 = u2 * u;
			Vector3 p[2], d[2];
			for (int k = 0; k < 2; ++k)
			{
				p[k] = start[k] * (2.0f * u3 - 3.0f * u2 + 1.0f) + tangent0[k] * (u3 - 2.0f * u2 + u) + end[k] * (3.0f * u2 - 2.0f * u3) + tangent1[k] * (u3 - u2);
				d[k] = (start[k] - end[k]) * (6.0f * u2 - 6.0f * u) + tangent0[k] * (3.0f * u2 - 4.0f * u + 1.0f) + tangent1[k] * (3.0f * u2 - 2.0f * u);
			}
			Vector3 pos = p[0] + (p[1] - p[0]) * v, du = d[0] + (d[1] - d[0]) * v, dv = p[1] - p[0], frame[3];
			Frame(du, dv, frame);
			pos += frame[2] * Verts[i].Above;
			if (strength > 0.0f)
			{
				const float way = ((float)Index + u) / (float)Count; // 0 at the fixed edge, 1 at the free end
				const float a = 5.6f * way - 2.7f * t + offset + 0.7f * v, b = 10.3f * way - 4.3f * t + 1.7f * offset - 1.1f * v, c = 1.5f * way + 0.9f * t + 0.6f * offset;
				const float wave = 0.62f * std::sin(a) + 0.27f * std::sin(b) + 0.18f * std::sin(c);
				const float slope = 0.62f * 5.6f * std::cos(a) + 0.27f * 10.3f * std::cos(b) + 0.18f * 1.5f * std::cos(c);
				const Vector3 out = frame[2];
				pos += out * (strength * way * wave);
				du += out * (strength * (wave + way * slope) / (float)Count);
				dv += out * (strength * way * (0.62f * 0.7f * std::cos(a) - 0.27f * 1.1f * std::cos(b)));
				Frame(du, dv, frame);
			}
			verts[i] = pos;
			if (normals)
			{
				const Vector3 & n = Verts[i].Normal;
				normals[i] = frame[0] * n.X + frame[1] * n.Y + frame[2] * n.Z;
			}
		}
	}
};
