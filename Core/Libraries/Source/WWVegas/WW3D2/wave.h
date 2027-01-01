// Definitive Edition: cloth of the new models that waves in the vertex shader.
//
// A mesh is such a cloth if its first pass has a second pair of texture coordinates but no second texture:
// U = how freely the point moves (0 at the pole, 1 at the free end), V = distance from the fixed edge along the cloth.
// The movement itself is clothWave() in D3D11SceneLight.cpp.
#pragma once

#include "WWMath/vector3.h"

class Matrix3D;

struct WaveStruct
{
	Vector3	Across;	// the direction in which the cloth is moved, longer than 1 if the model was scaled
	float		Length;	// longest way from the fixed edge
};

/// Strength of the movement at a place in the world, about 1.
float Wind_On_Cloth(const Vector3 & place);

/// Before and after the mesh is drawn. Without a wave nothing is done.
void Begin_Wave(const WaveStruct * wave, const Matrix3D & world);
void End_Wave(const WaveStruct * wave);

/// The triangles until End_Water() are a surface of water: waves, reflections and glints come on top of the colour of the original.
/// color: 0x00RRGGBB, the light of the points as it is without fog of war
void Begin_Water(unsigned color);
void End_Water();
