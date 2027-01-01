/*
**	Definitive Edition: Doubles the resolution of a picture with an edge directed interpolation (directional cubic
**	convolution), so that slanted edges stay smooth. Used for the 2D interface and the mouse cursors.
**	Only used for drawing, has no influence on the game logic.
**
**	This program is free software: you can redistribute it and/or modify it under the terms of the
**	GNU General Public License as published by the Free Software Foundation, version 3 or later.
*/

#pragma once

#include "Lib/BaseType.h"
#include <algorithm>
#include <cstdlib>
#include <thread>
#include <vector>

namespace smoothimage
{

template <class Func> void forRows(int rows, const Func &func)
{
	// Small pictures (mouse pointers) alone: on a busy computer waiting for the helpers of every single frame took minutes.
	const int count = rows < 512 ? 1 : std::clamp((int)std::thread::hardware_concurrency(), 1, 8);
	std::vector<std::thread> threads;
	for (int i = 1; i < count; ++i)
		threads.emplace_back([&func, rows, count, i] { func(rows * i / count, rows * (i + 1) / count); });
	func(0, rows / count);
	for (size_t i = 0; i < threads.size(); ++i)
		threads[i].join();
}

struct Pixels
{
	int w, h;
	std::vector<UnsignedInt> color;
	std::vector<short> tone; ///< brightness and alpha, for finding the edges

	Pixels(int width, int height) : w(width), h(height), color(width * height), tone(width * height) {}
	int index(int x, int y) const { return std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1); }
	void set(int i, UnsignedInt c)
	{
		const int a = c >> 24;
		const int light = (((c >> 16) & 255) * 2 + ((c >> 8) & 255) * 5 + (c & 255)) / 8;
		color[i] = c;
		tone[i] = (short)(light * a / 255 + a);
	}
};

// Cubic interpolation in the middle of four pixels on a line.
inline UnsignedInt middle(UnsignedInt a, UnsignedInt b, UnsignedInt c, UnsignedInt d)
{
	UnsignedInt result = 0;
	for (int shift = 0; shift < 32; shift += 8)
	{
		const int v = (9 * (int)(((b >> shift) & 255) + ((c >> shift) & 255)) - (int)((a >> shift) & 255) - (int)((d >> shift) & 255) + 8) >> 4;
		result |= (UnsignedInt)std::clamp(v, 0, 255) << shift;
	}
	return result;
}

// Prefers the direction with the smaller changes, because the edge runs along it.
inline UnsignedInt choose(UnsignedInt p1, int change1, UnsignedInt p2, int change2)
{
	if (100 * (1 + change1) > 115 * (1 + change2)) return p2;
	if (100 * (1 + change2) > 115 * (1 + change1)) return p1;
	const float r = (1.0f + change2) / (1.0f + change1);
	const float r5 = r * r * r * r * r;
	const int w1 = (int)(256.0f * r5 / (1.0f + r5));
	UnsignedInt result = 0;
	for (int shift = 0; shift < 32; shift += 8)
		result |= ((((p1 >> shift) & 255) * w1 + ((p2 >> shift) & 255) * (256 - w1) + 128) >> 8) << shift;
	return result;
}

inline void enlarge(const Pixels &s, UnsignedInt *dest, int destPitch)
{
	Pixels o(s.w * 2, s.h * 2);

	forRows(s.h, [&](int from, int to) {
		for (int y = from; y < to; ++y)
			for (int x = 0; x < s.w; ++x)
			{
				const int i = y * s.w + x;
				o.color[y * 2 * o.w + x * 2] = s.color[i];
				o.tone[y * 2 * o.w + x * 2] = s.tone[i];

				int up = 0, down = 0; // changes along / and along the other diagonal
				for (int v = -1; v < 2; ++v)
					for (int u = -1; u < 2; ++u)
					{
						up += abs(s.tone[s.index(x + u + 1, y + v)] - s.tone[s.index(x + u, y + v + 1)]);
						down += abs(s.tone[s.index(x + u, y + v)] - s.tone[s.index(x + u + 1, y + v + 1)]);
					}
				const UnsignedInt p1 = middle(s.color[s.index(x + 2, y - 1)], s.color[s.index(x + 1, y)], s.color[s.index(x, y + 1)], s.color[s.index(x - 1, y + 2)]);
				const UnsignedInt p2 = middle(s.color[s.index(x - 1, y - 1)], s.color[i], s.color[s.index(x + 1, y + 1)], s.color[s.index(x + 2, y + 2)]);
				o.set((y * 2 + 1) * o.w + x * 2 + 1, choose(p1, up, p2, down));
			}
	});

	// Mirrors at the border and keeps the parity, so that only finished pixels are read.
	const auto at = [&o](int x, int y) {
		if (x < 0) x = -x;
		if (y < 0) y = -y;
		if (x >= o.w) x -= (x - o.w + 2) & ~1;
		if (y >= o.h) y -= (y - o.h + 2) & ~1;
		return y * o.w + x;
	};
	forRows(o.h, [&](int from, int to) {
		for (int y = from; y < to; ++y)
			for (int x = (y & 1) ^ 1; x < o.w; x += 2)
			{
				const auto t = [&](int u, int v) { return (int)o.tone[at(x + u, y + v)]; };
				const int across = abs(t(-1, 0) - t(1, 0)) + abs(t(-3, 0) - t(-1, 0)) + abs(t(1, 0) - t(3, 0))
					+ abs(t(-2, -1) - t(0, -1)) + abs(t(0, -1) - t(2, -1)) + abs(t(-2, 1) - t(0, 1)) + abs(t(0, 1) - t(2, 1))
					+ abs(t(-1, -2) - t(1, -2)) + abs(t(-1, 2) - t(1, 2));
				const int along = abs(t(0, -1) - t(0, 1)) + abs(t(0, -3) - t(0, -1)) + abs(t(0, 1) - t(0, 3))
					+ abs(t(-1, -2) - t(-1, 0)) + abs(t(-1, 0) - t(-1, 2)) + abs(t(1, -2) - t(1, 0)) + abs(t(1, 0) - t(1, 2))
					+ abs(t(-2, -1) - t(-2, 1)) + abs(t(2, -1) - t(2, 1));
				const UnsignedInt p1 = middle(o.color[at(x - 3, y)], o.color[at(x - 1, y)], o.color[at(x + 1, y)], o.color[at(x + 3, y)]);
				const UnsignedInt p2 = middle(o.color[at(x, y - 3)], o.color[at(x, y - 1)], o.color[at(x, y + 1)], o.color[at(x, y + 3)]);
				o.color[y * o.w + x] = choose(p1, across, p2, along);
			}
	});

	// The original pixels are now at the even positions, which is half a pixel beside their place.
	forRows(o.h, [&](int from, int to) {
		for (int y = from; y < to; ++y)
		{
			UnsignedInt *line = (UnsignedInt *)((char *)dest + y * destPitch);
			for (int x = 0; x < o.w; ++x)
			{
				const UnsignedInt a = o.color[o.index(x, y)], b = o.color[o.index(x - 1, y)], c = o.color[o.index(x, y - 1)], d = o.color[o.index(x - 1, y - 1)];
				UnsignedInt result = 0;
				for (int shift = 0; shift < 32; shift += 8)
					result |= ((((a >> shift) & 255) + ((b >> shift) & 255) + ((c >> shift) & 255) + ((d >> shift) & 255) + 2) >> 2) << shift;
				line[x] = result;
			}
		}
	});
}

} // namespace smoothimage
