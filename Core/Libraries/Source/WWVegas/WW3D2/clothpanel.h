/*
**	Definitive Edition: Finds the panels that the flags, banners and tarps of the original consist of.
**
**	A panel hangs on its bone like a door: one edge lies at the bone, the opposite one carries the next panel. This is all that is
**	asked, so flags on poles (they run along x), banners on walls (they hang along -y) and arched tarps are found in the same way.
**	Used when a mesh is read (it gets more triangles then, modelsmooth.h) and when the object is put together (hlod.cpp).
*/
#pragma once

#include <cmath>
#include <cstddef>
#include <cstring>
#include <string>

namespace clothpanel
{

inline bool contains(const char * text, const char * part) // part in small letters
{
	std::string low(text ? text : "");
	for (size_t i = 0; i < low.size(); ++i)
		if (low[i] >= 'A' && low[i] <= 'Z')
			low[i] = (char)(low[i] + 32);
	return low.find(part) != std::string::npos;
}

enum Kind { NONE, FLAG, BANNER, TARP };

inline Kind kindOf(const char * mesh, const char * texture)
{
	if (contains(mesh, "pole") || contains(mesh, "rope"))
		return NONE;
	if (contains(mesh, "banner"))
		return BANNER; // they hang on walls and may not go through them
	if (contains(mesh, "tarp") || contains(texture, "utcloth"))
		return contains(mesh, "flag") ? FLAG : TARP;
	if (contains(mesh, "flag") || contains(mesh, "pennant") || contains(texture, "housecolor") || contains(texture, "flag"))
		return FLAG;
	return NONE;
}

struct Panel
{
	int start[2], end[2]; // numbers of the vertices at the corners
};

/// pos: x, y and z of all vertices one after the other
inline bool find(const float * pos, size_t count, Panel & panel)
{
	if (count < 4)
		return false;
	float low[3], high[3], sum[3] = { 0.0f, 0.0f, 0.0f };
	for (int k = 0; k < 3; ++k)
		low[k] = high[k] = pos[k];
	for (size_t i = 0; i < count; ++i)
		for (int k = 0; k < 3; ++k)
		{
			const float p = pos[i * 3 + k];
			low[k] = p < low[k] ? p : low[k];
			high[k] = p > high[k] ? p : high[k];
			sum[k] += p;
		}
	int along = 0;
	for (int k = 1; k < 3; ++k)
		if (std::fabs(sum[k]) > std::fabs(sum[along]))
			along = k;
	const float sign = sum[along] > 0.0f ? 1.0f : -1.0f;
	const float length = sign > 0.0f ? high[along] : -low[along], before = sign > 0.0f ? low[along] : -high[along];
	int across = (along + 1) % 3;
	if (high[(along + 2) % 3] - low[(along + 2) % 3] > high[across] - low[across])
		across = (along + 2) % 3;
	const float width = high[across] - low[across];
	if (length <= 0.05f || width <= 0.05f || before < -0.15f * length)
		return false;
	int * corner[4] = { &panel.start[0], &panel.start[1], &panel.end[0], &panel.end[1] };
	for (int c = 0; c < 4; ++c)
	{
		float best = -1.0e9f;
		for (size_t i = 0; i < count; ++i)
		{
			const float x = pos[i * 3 + along] * sign / length, y = (pos[i * 3 + across] - low[across]) / width;
			const float value = (c >= 2 ? x : -x) + (c & 1 ? y : -y);
			if (value > best + 1.0e-5f)
			{
				best = value;
				*corner[c] = (int)i;
			}
		}
		const float at = pos[*corner[c] * 3 + along] * sign;
		if (c >= 2 ? at < 0.6f * length : at > 0.2f * length)
			return false;
	}
	return std::fabs(pos[panel.start[1] * 3 + across] - pos[panel.start[0] * 3 + across]) > 0.3f * width
		&& std::fabs(pos[panel.end[1] * 3 + across] - pos[panel.end[0] * 3 + across]) > 0.3f * width;
}

} // namespace clothpanel
