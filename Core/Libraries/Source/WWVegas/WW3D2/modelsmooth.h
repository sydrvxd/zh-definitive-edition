/*
**	Definitive Edition: Rounds the curved parts of a model while it is loaded.
**
**	Input and output are the raw sub chunks of one W3D mesh. Edges of surfaces that the artists marked as curved (their
**	vertex normals change along the edge) are split at the middle, and the new point is moved onto an arc. All faces that
**	touch such an edge use the same new point, therefore no gaps appear. Flat walls and hard edges stay as they are.
**	Only the picture changes: bones, collision data and everything that the game logic uses are not touched.
*/
#pragma once

#include "clothpanel.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace modelsmooth
{

// The threads that load ahead work here at the same time as the match. The memory comes from a heap of its own, because the one of the game
// has a single lock: the match would have to wait for a thread that holds it and does not get a processor.
template <typename T> struct Memory
{
	typedef T value_type;
	Memory() = default;
	template <typename U> Memory(const Memory<U> &) {}
	T * allocate(size_t n)
	{
		void * p = allocateBytes(n * sizeof(T));
		if (!p)
			throw std::bad_alloc();
		return static_cast<T *>(p);
	}
	void deallocate(T * p, size_t) { freeBytes(p); }
	template <typename U> bool operator==(const Memory<U> &) const { return true; }

private:
#ifdef _WIN32
	static HANDLE heap()
	{
		static const HANDLE h = HeapCreate(0, 0, 0);
		return h;
	}
	static void * allocateBytes(size_t n) { return HeapAlloc(heap(), 0, n); }
	static void freeBytes(void * p) { HeapFree(heap(), 0, p); }
#else
	static void * allocateBytes(size_t n) { return malloc(n); }
	static void freeBytes(void * p) { free(p); }
#endif
};
template <typename T> using Array = std::vector<T, Memory<T> >;
typedef Array<uint8_t> Bytes;

struct Vec
{
	float x, y, z;
	Vec(float a = 0.0f, float b = 0.0f, float c = 0.0f) : x(a), y(b), z(c) {}
	Vec operator + (const Vec & o) const { return Vec(x + o.x, y + o.y, z + o.z); }
	Vec operator - (const Vec & o) const { return Vec(x - o.x, y - o.y, z - o.z); }
	Vec operator * (float f) const { return Vec(x * f, y * f, z * f); }
};
inline float dot(const Vec & a, const Vec & b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(const Vec & a, const Vec & b) { return Vec(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
inline float length(const Vec & a) { return std::sqrt(dot(a, a)); }
inline Vec unit(const Vec & a) { const float l = length(a); return l > 1e-12f ? a * (1.0f / l) : Vec(); }

struct Limits
{
	float splitCos = 0.940f;    // edges are split while the direction of the surface changes by more than 20 degrees
	float creaseCos = 0.400f;   // faces that meet at more than 66 degrees are a corner, for example of a box
	float turnCos = 0.170f;     // the same for the outline of a surface, 80 degrees
	float maxMove = 4.0f;       // no point moves further than this, so that large ground plates keep their shape
	float bandLength = 10.0f;   // faces between two corners that are longer than this
	float bandWidth = 0.125f;   // and narrower than this share of their length stay straight
	int passes = 2;
	size_t maxVertices = 12000; // per mesh
};

enum Kind { PER_VERTEX, PER_FACE };

// One array of the file that has an entry for every vertex or face.
struct Channel
{
	enum Type { COPY, FLOATS, COLORS, FACE_TEXCOORDS } type;
	Kind kind;
	size_t stride;
	Bytes data;
};

struct Chunk
{
	uint32_t id;
	bool container;
	int channel;               // index in Mesh::channels or -1
	Bytes data;
	Array<Chunk> children;
};

struct Face { uint32_t v[3]; };

struct Mesh
{
	Array<Vec> pos, normal;
	Array<Face> faces;
	Array<Channel> channels;
};

inline uint32_t get32(const uint8_t * p) { uint32_t v; memcpy(&v, p, 4); return v; }
inline void put32(uint8_t * p, uint32_t v) { memcpy(p, &v, 4); }

// All edges of a mesh in one array, ordered by their two ends (the smaller number first). An edge is known by its place in this array.
struct Edge { uint32_t a, b, first, count; }; // the corners of the faces beside it are corners[first .. first + count - 1]

// Finds the number of a pair of numbers again.
class PairTable
{
public:
	explicit PairTable(size_t expected)
	{
		size_t size = 16;
		while (size < expected * 2)
			size *= 2;
		m_slots.resize(size, Slot{ 0, NONE });
	}
	// Returns the value of the pair and enters it if the pair is new.
	uint32_t insert(uint32_t a, uint32_t b, uint32_t value)
	{
		const uint64_t key = a < b ? ((uint64_t)a << 32) | b : ((uint64_t)b << 32) | a;
		const size_t mask = m_slots.size() - 1;
		size_t i = (size_t)((key * 0x9E3779B97F4A7C15ull) >> 32) & mask;
		for (; m_slots[i].value != NONE; i = (i + 1) & mask)
			if (m_slots[i].key == key)
				return m_slots[i].value;
		m_slots[i] = Slot{ key, value };
		if (++m_count * 2 > m_slots.size())
			grow();
		return value;
	}
	enum : uint32_t { NONE = 0xffffffffu };

private:
	struct Slot { uint64_t key; uint32_t value; };
	void grow()
	{
		Array<Slot> old(m_slots.size() * 2, Slot{ 0, NONE });
		old.swap(m_slots);
		m_count = 0;
		for (const Slot & s : old)
			if (s.value != NONE)
				insert((uint32_t)(s.key >> 32), (uint32_t)s.key, s.value);
	}
	Array<Slot> m_slots;
	size_t m_count = 0;
};

// The other ends of the outline edges at a point. Only the number and the first two are needed.
struct Ends
{
	uint32_t count = 0, end[2] = { 0, 0 };
	void add(uint32_t where) { if (count < 2) end[count] = where; ++count; }
};

inline uint32_t findEdge(const Array<Edge> & edges, uint32_t a, uint32_t b)
{
	const Edge wanted = { a < b ? a : b, a < b ? b : a, 0, 0 };
	const Array<Edge>::const_iterator e = std::lower_bound(edges.begin(), edges.end(), wanted, [](const Edge & l, const Edge & r) { return l.a != r.a ? l.a < r.a : l.b < r.b; });
	return e != edges.end() && e->a == wanted.a && e->b == wanted.b ? (uint32_t)(e - edges.begin()) : (uint32_t)PairTable::NONE;
}

inline uint32_t findRoot(Array<uint32_t> & p, uint32_t i)
{
	while (p[i] != i) { p[i] = p[p[i]]; i = p[i]; }
	return i;
}

// Middle of the arc from a to b with the tangents ta and tb (both point from a to b).
inline Vec arcMiddle(const Vec & a, const Vec & b, Vec ta, Vec tb)
{
	const Vec chord = b - a;
	const float l = length(chord);
	const Vec dir = unit(chord);
	ta = unit(ta);
	tb = unit(tb);
	const float ca = dot(ta, dir), cb = dot(tb, dir);
	if (ca < 0.35f || cb < 0.35f)
		return (a + b) * 0.5f;
	// This length of the handles gives an exact arc of a circle.
	const Vec c1 = a + ta * (2.0f * l / (3.0f * (1.0f + ca)));
	const Vec c2 = b - tb * (2.0f * l / (3.0f * (1.0f + cb)));
	return (a + b) * 0.125f + (c1 + c2) * 0.375f;
}

inline Vec alongSurface(const Vec & chord, const Vec & normal) { return chord - normal * dot(chord, normal); }

// Splits every curved edge once. Returns false if there is nothing to do.
inline bool subdivide(Mesh & m, const Limits & lim, bool all = false)
{
	const size_t vertexCount = m.pos.size(), faceCount = m.faces.size();

	// Vertices at the same place get the same number.
	Array<uint32_t> place(vertexCount);
	{
		struct Key { int32_t x, y, z; };
		Array<Key> keys(vertexCount);
		size_t size = 16;
		while (size < vertexCount * 2)
			size *= 2;
		Array<uint32_t> table(size, PairTable::NONE);
		for (size_t i = 0; i < vertexCount; ++i)
		{
			const Key k = { (int32_t)std::floor(m.pos[i].x * 512.0f + 0.5f), (int32_t)std::floor(m.pos[i].y * 512.0f + 0.5f), (int32_t)std::floor(m.pos[i].z * 512.0f + 0.5f) };
			keys[i] = k;
			uint64_t hash = ((uint64_t)(uint32_t)k.x << 32 | (uint32_t)k.y) * 0x9E3779B97F4A7C15ull;
			hash = (hash ^ (hash >> 32) ^ (uint32_t)k.z) * 0x9E3779B97F4A7C15ull;
			size_t slot = (size_t)(hash >> 32) & (size - 1);
			while (table[slot] != PairTable::NONE && (keys[table[slot]].x != k.x || keys[table[slot]].y != k.y || keys[table[slot]].z != k.z))
				slot = (slot + 1) & (size - 1);
			if (table[slot] == PairTable::NONE)
				table[slot] = (uint32_t)i;
			place[i] = table[slot];
		}
	}

	// The edges with the corners (face * 3 + first corner of the edge) that they belong to. First they are put into order by their
	// smaller end, then the few with the same smaller end by the other one. Corners of the same edge stay in the order of the faces.
	Array<Vec> faceNormal(faceCount);
	Array<Edge> edges;
	Array<uint32_t> corners;
	Array<uint32_t> edgeOf(faceCount * 3, PairTable::NONE);
	{
		struct Entry { uint32_t b, corner; };
		Array<uint32_t> start(vertexCount + 1, 0);
		for (size_t f = 0; f < faceCount; ++f)
		{
			const uint32_t * v = m.faces[f].v;
			faceNormal[f] = unit(cross(m.pos[v[1]] - m.pos[v[0]], m.pos[v[2]] - m.pos[v[0]]));
			if (dot(faceNormal[f], faceNormal[f]) < 0.5f)
				continue; // no area
			for (int c = 0; c < 3; ++c)
			{
				const uint32_t p = place[v[c]], q = place[v[(c + 1) % 3]];
				if (p != q)
					++start[(p < q ? p : q) + 1];
			}
		}
		for (size_t i = 0; i < vertexCount; ++i)
			start[i + 1] += start[i];
		Array<Entry> entries(start[vertexCount]);
		Array<uint32_t> next(start.begin(), start.end() - 1);
		for (size_t f = 0; f < faceCount; ++f)
		{
			if (dot(faceNormal[f], faceNormal[f]) < 0.5f)
				continue;
			const uint32_t * v = m.faces[f].v;
			for (int c = 0; c < 3; ++c)
			{
				const uint32_t p = place[v[c]], q = place[v[(c + 1) % 3]];
				if (p != q)
					entries[next[p < q ? p : q]++] = Entry{ p < q ? q : p, (uint32_t)(f * 3 + c) };
			}
		}
		edges.reserve(entries.size());
		corners.resize(entries.size());
		for (size_t p = 0; p < vertexCount; ++p)
		{
			const auto begin = entries.begin() + start[p], end = entries.begin() + start[p + 1];
			std::sort(begin, end, [](const Entry & x, const Entry & y) { return x.b != y.b ? x.b < y.b : x.corner < y.corner; });
			for (auto e = begin; e != end; ++e)
			{
				const uint32_t at = (uint32_t)(e - entries.begin());
				if (e == begin || e->b != (e - 1)->b)
					edges.push_back(Edge{ (uint32_t)p, e->b, at, 0 });
				++edges.back().count;
				corners[at] = e->corner;
				edgeOf[e->corner] = (uint32_t)(edges.size() - 1);
			}
		}
	}
	const size_t edgeCount = edges.size();

	// The corner of a face that lies at the given place.
	struct Corner { static uint32_t at(const Mesh & mesh, const Array<uint32_t> & pl, uint32_t face, uint32_t where)
	{
		for (int c = 0; c < 3; ++c)
			if (pl[mesh.faces[face].v[c]] == where)
				return face * 3 + c;
		return face * 3;
	} };

	// Join the corners around a vertex as far as the surface is smooth there.
	Array<uint32_t> group(faceCount * 3);
	for (size_t i = 0; i < group.size(); ++i)
		group[i] = (uint32_t)i;
	Array<uint8_t> smooth(edgeCount);
	for (size_t i = 0; i < edgeCount; ++i)
	{
		const Edge & e = edges[i];
		bool isSmooth = e.count == 2;
		if (isSmooth)
		{
			const uint32_t f0 = corners[e.first] / 3, f1 = corners[e.first + 1] / 3;
			isSmooth = dot(faceNormal[f0], faceNormal[f1]) > lim.creaseCos;
			for (int end = 0; end < 2 && isSmooth; ++end)
			{
				const uint32_t where = end ? e.b : e.a;
				const uint32_t a = Corner::at(m, place, f0, where), b = Corner::at(m, place, f1, where);
				isSmooth = dot(m.normal[m.faces[f0].v[a % 3]], m.normal[m.faces[f1].v[b % 3]]) > 0.985f;
			}
			if (isSmooth)
			{
				for (int end = 0; end < 2; ++end)
				{
					const uint32_t where = end ? e.b : e.a;
					group[findRoot(group, Corner::at(m, place, f0, where))] = findRoot(group, Corner::at(m, place, f1, where));
				}
			}
		}
		smooth[i] = isSmooth;
	}

	// Triangles that lie in one plane count as one face.
	Array<uint32_t> patch(faceCount);
	Array<float> area(faceCount, 0.0f);
	for (size_t f = 0; f < faceCount; ++f)
		patch[f] = (uint32_t)f;
	for (const Edge & e : edges)
		if (e.count == 2 && dot(faceNormal[corners[e.first] / 3], faceNormal[corners[e.first + 1] / 3]) > 0.9995f)
			patch[findRoot(patch, corners[e.first] / 3)] = findRoot(patch, corners[e.first + 1] / 3);
	for (size_t f = 0; f < faceCount; ++f)
		area[findRoot(patch, (uint32_t)f)] += length(cross(m.pos[m.faces[f].v[1]] - m.pos[m.faces[f].v[0]], m.pos[m.faces[f].v[2]] - m.pos[m.faces[f].v[0]]));

	// Direction of the surface for every group. It is weighted by the angles, so that the way a face is cut into triangles does
	// not matter, and by the size of the faces: large flat faces stay flat and the small ones beside them get the curve.
	Array<Vec> surface(faceCount * 3);
	for (size_t f = 0; f < faceCount; ++f)
		for (int c = 0; c < 3; ++c)
		{
			const Vec p = m.pos[m.faces[f].v[c]];
			const float cosine = dot(unit(m.pos[m.faces[f].v[(c + 1) % 3]] - p), unit(m.pos[m.faces[f].v[(c + 2) % 3]] - p));
			const uint32_t root = findRoot(group, (uint32_t)(f * 3 + c));
			const float size = area[findRoot(patch, (uint32_t)f)];
			surface[root] = surface[root] + faceNormal[f] * (size * size * std::acos(cosine < -1.0f ? -1.0f : cosine > 1.0f ? 1.0f : cosine));
		}
	for (size_t i = 0; i < surface.size(); ++i)
		surface[i] = unit(surface[i]);

	// Outline edges of every group.
	Array<Ends> outline(faceCount * 3); // group -> places at the other end
	for (size_t k = 0; k < edgeCount; ++k)
	{
		if (smooth[k])
			continue;
		const Edge & e = edges[k];
		for (uint32_t i = 0; i < e.count; ++i)
		{
			const uint32_t f = corners[e.first + i] / 3;
			outline[findRoot(group, Corner::at(m, place, f, e.a))].add(e.b);
			outline[findRoot(group, Corner::at(m, place, f, e.b))].add(e.a);
		}
	}

	// Sharp corners in the outline of a smooth surface. A long and narrow face between two of them is the band around the edge
	// of a square roof and stays straight. A short one belongs to a barrel or a pipe with four sides, which becomes round.
	Array<uint8_t> corner(faceCount * 3, 0);
	for (size_t g = 0; g < outline.size(); ++g)
		if (outline[g].count == 2)
		{
			const Vec here = m.pos[place[m.faces[g / 3].v[g % 3]]];
			corner[g] = dot(unit(m.pos[outline[g].end[0]] - here), unit(m.pos[outline[g].end[1]] - here)) > -lim.turnCos;
		}

	// Find the new middle of all curved edges.
	Array<Vec> middle(edgeCount);
	Array<uint8_t> hasMiddle(edgeCount, 0);
	size_t middleCount = 0;
	Array<uint8_t> curvedGroup(faceCount * 3, 0);
	for (size_t k = 0; k < edgeCount; ++k)
	{
		const Edge & e = edges[k];
		const uint32_t pa = e.a, pb = e.b;
		const Vec a = m.pos[pa], b = m.pos[pb], chord = b - a;
		Vec sum;
		int count = 0;
		const uint32_t sides = smooth[k] ? 1 : e.count;
		for (uint32_t i = 0; i < sides; ++i)
		{
			const uint32_t f = corners[e.first + i] / 3;
			const uint32_t ca = Corner::at(m, place, f, pa), cb = Corner::at(m, place, f, pb);
			const uint32_t ga = findRoot(group, ca), gb = findRoot(group, cb);
			const Vec na = surface[ga], nb = surface[gb];
			// The surface has to be drawn as curved and also has to be curved.
			if (dot(na, nb) > lim.splitCos || dot(m.normal[m.faces[f].v[ca % 3]], m.normal[m.faces[f].v[cb % 3]]) > lim.splitCos)
				continue;
			const uint32_t * v = m.faces[f].v;
			const float chordLength = length(chord), width = length(cross(m.pos[v[1]] - m.pos[v[0]], m.pos[v[2]] - m.pos[v[0]])) / chordLength;
			if (corner[ga] && corner[gb] && chordLength > lim.bandLength && width < chordLength * lim.bandWidth)
				continue;
			Vec ta = alongSurface(chord, na), tb = alongSurface(chord, nb);
			if (!smooth[k])
			{
				// Outline: continue the line of the neighbouring outline edges, so that a flat ring stays flat.
				for (int end = 0; end < 2; ++end)
				{
					const Ends & o = outline[end ? gb : ga];
					const uint32_t here = end ? pb : pa, there = end ? pa : pb;
					if (o.count != 2 || (o.end[0] != there && o.end[1] != there))
						continue;
					const Vec next = m.pos[o.end[0] == there ? o.end[1] : o.end[0]] - m.pos[here]; // long edges have more weight
					const Vec dir = m.pos[there] - m.pos[here];
					if (dot(unit(next), unit(dir)) > -lim.turnCos)
						continue;
					(end ? tb : ta) = end ? next - dir : dir - next;
				}
			}
			sum = sum + arcMiddle(a, b, ta, tb);
			++count;
			curvedGroup[ga] = curvedGroup[gb] = 1;
		}
		if (count && length(sum * (1.0f / count) - (a + b) * 0.5f) <= lim.maxMove)
		{
			middle[k] = sum * (1.0f / count);
			hasMiddle[k] = 1;
			++middleCount;
		}
	}

	// Lids are often separate flat parts without any mark. Round them if they are regular polygons, like the wall below them.
	{
		Array<Ends> open(vertexCount); // place -> neighbours along open edges
		for (const Edge & e : edges)
			if (e.count == 1)
			{
				open[e.a].add(e.b);
				open[e.b].add(e.a);
			}
		Array<uint8_t> seen(vertexCount, 0);
		uint32_t loop[18], loopEdge[18];
		for (size_t p = 0; p < vertexCount; ++p)
		{
			if (!open[p].count || seen[p])
				continue;
			size_t n = 0;
			uint32_t last = (uint32_t)p, now = (uint32_t)p;
			bool good = true;
			while (good)
			{
				const Ends & o = open[now];
				good = o.count == 2 && n < 18;
				if (!good)
					break;
				seen[now] = 1;
				loop[n++] = now;
				const uint32_t next = n == 1 || o.end[0] != last ? o.end[0] : o.end[1];
				last = now;
				now = next;
				if (now == loop[0])
					break;
			}
			if (!good || n < 6)
				continue;
			const float side = length(m.pos[loop[1]] - m.pos[loop[0]]), turn = std::cos(6.2831853f / n);
			const Vec axis = unit(cross(m.pos[loop[1]] - m.pos[loop[0]], m.pos[loop[2]] - m.pos[loop[1]]));
			for (size_t i = 0; i < n; ++i)
				loopEdge[i] = findEdge(edges, loop[i], loop[(i + 1) % n]);
			for (size_t i = 0; i < n && good; ++i)
			{
				const Vec d0 = m.pos[loop[(i + 1) % n]] - m.pos[loop[i]], d1 = m.pos[loop[(i + 2) % n]] - m.pos[loop[(i + 1) % n]];
				good = std::fabs(length(d0) - side) < side * 0.08f && std::fabs(dot(unit(d0), unit(d1)) - turn) < 0.08f && std::fabs(dot(unit(d0), axis)) < 0.02f
					&& std::fabs(dot(faceNormal[corners[edges[loopEdge[i]].first] / 3], axis)) > 0.99f;
			}
			for (size_t i = 0; i < n && good; ++i)
			{
				const Vec before = m.pos[loop[(i + n - 1) % n]], a = m.pos[loop[i]], b = m.pos[loop[(i + 1) % n]], after = m.pos[loop[(i + 2) % n]];
				const Vec mid = arcMiddle(a, b, b - before, after - a);
				if (length(mid - (a + b) * 0.5f) <= lim.maxMove && !hasMiddle[loopEdge[i]])
				{
					middle[loopEdge[i]] = mid;
					hasMiddle[loopEdge[i]] = 1;
					++middleCount;
				}
			}
		}
	}
	if (all) // only cut, the shape stays the same
		for (size_t k = 0; k < edgeCount; ++k)
		{
			middle[k] = (m.pos[edges[k].a] + m.pos[edges[k].b]) * 0.5f;
			middleCount += !hasMiddle[k];
			hasMiddle[k] = 1;
		}
	if (!middleCount || vertexCount + middleCount * 2 > lim.maxVertices)
		return false;

	// The shading follows the new shape.
	{
		Array<int64_t> owner(vertexCount, -1);
		for (size_t i = 0; i < group.size(); ++i)
		{
			const uint32_t v = m.faces[i / 3].v[i % 3];
			const int64_t g = findRoot(group, (uint32_t)i);
			owner[v] = owner[v] == -1 || owner[v] == g ? g : -2;
		}
		for (size_t v = 0; v < vertexCount; ++v)
			if (owner[v] >= 0 && curvedGroup[(size_t)owner[v]] && dot(surface[(size_t)owner[v]], m.normal[v]) > 0.9f)
				m.normal[v] = surface[(size_t)owner[v]];
	}

	// New vertices.
	PairTable added(middleCount * 2);
	struct Adder { static uint32_t add(Mesh & mesh, PairTable & list, uint32_t a, uint32_t b, const Vec & where)
	{
		const uint32_t index = (uint32_t)mesh.pos.size(), old = list.insert(a, b, index);
		if (old != index)
			return old;
		mesh.pos.push_back(where);
		Vec n = unit(mesh.normal[a] + mesh.normal[b]);
		if (!(dot(n, n) > 0.5f))
			n = mesh.normal[a];
		mesh.normal.push_back(n);
		for (size_t i = 0; i < mesh.channels.size(); ++i)
		{
			Channel & c = mesh.channels[i];
			if (c.kind != PER_VERTEX)
				continue;
			const size_t end = c.data.size();
			c.data.resize(end + c.stride);
			uint8_t * value = &c.data[end];
			memcpy(value, &c.data[a * c.stride], c.stride);
			const uint8_t * other = &c.data[b * c.stride];
			if (c.type == Channel::FLOATS)
				for (size_t j = 0; j + 4 <= c.stride; j += 4)
				{
					float x, y;
					memcpy(&x, value + j, 4);
					memcpy(&y, other + j, 4);
					x = (x + y) * 0.5f;
					memcpy(value + j, &x, 4);
				}
			else if (c.type == Channel::COLORS)
				for (size_t j = 0; j < c.stride; ++j)
					value[j] = (uint8_t)((value[j] + other[j] + 1) / 2);
		}
		return index;
	} };
	for (Channel & c : m.channels)
		if (c.kind == PER_VERTEX)
			c.data.reserve(c.data.size() + middleCount * 2 * c.stride);
	m.pos.reserve(vertexCount + middleCount * 2);
	m.normal.reserve(vertexCount + middleCount * 2);

	Array<Face> faces;
	Array<uint32_t> parent;
	faces.reserve(faceCount * 2);
	parent.reserve(faceCount * 2);
	for (size_t f = 0; f < faceCount; ++f)
	{
		const Face face = m.faces[f];
		uint32_t mid[3];
		bool has[3];
		int n = 0;
		for (int c = 0; c < 3; ++c)
		{
			const uint32_t a = face.v[c], b = face.v[(c + 1) % 3];
			uint32_t edge = edgeOf[f * 3 + c];
			if (edge == PairTable::NONE && place[a] != place[b]) // a face without area can lie beside an edge that is cut
				edge = findEdge(edges, place[a], place[b]);
			has[c] = edge != PairTable::NONE && hasMiddle[edge];
			if (has[c]) { mid[c] = Adder::add(m, added, a, b, middle[edge]); ++n; }
		}
		const size_t firstPart = faces.size();
		if (n == 0)
			faces.push_back(face);
		else if (n == 3)
		{
			const Face p[4] = { { { face.v[0], mid[0], mid[2] } }, { { mid[0], face.v[1], mid[1] } }, { { mid[2], mid[1], face.v[2] } }, { { mid[0], mid[1], mid[2] } } };
			faces.insert(faces.end(), p, p + 4);
		}
		else if (n == 1)
		{
			const int c = has[0] ? 0 : has[1] ? 1 : 2;
			const Face p[2] = { { { face.v[c], mid[c], face.v[(c + 2) % 3] } }, { { mid[c], face.v[(c + 1) % 3], face.v[(c + 2) % 3] } } };
			faces.insert(faces.end(), p, p + 2);
		}
		else
		{
			// Edges c and c+1 are split, they meet at the corner c+1. Cut the rest along its shorter diagonal.
			const int c = !has[2] ? 0 : !has[0] ? 1 : 2;
			const uint32_t a = face.v[c], b = face.v[(c + 1) % 3], d = face.v[(c + 2) % 3], ab = mid[c], bd = mid[(c + 1) % 3];
			const Face first = { { ab, b, bd } };
			faces.push_back(first);
			if (length(m.pos[a] - m.pos[bd]) < length(m.pos[ab] - m.pos[d]))
			{
				const Face p[2] = { { { a, ab, bd } }, { { a, bd, d } } };
				faces.insert(faces.end(), p, p + 2);
			}
			else
			{
				const Face p[2] = { { { a, ab, d } }, { { ab, bd, d } } };
				faces.insert(faces.end(), p, p + 2);
			}
		}
		parent.resize(parent.size() + faces.size() - firstPart, (uint32_t)f);
	}
	for (size_t i = 0; i < m.channels.size(); ++i)
	{
		Channel & c = m.channels[i];
		if (c.kind != PER_FACE)
			continue;
		Bytes data(faces.size() * c.stride);
		for (size_t f = 0; f < faces.size(); ++f)
			memcpy(&data[f * c.stride], &c.data[parent[f] * c.stride], c.stride);
		c.data.swap(data);
	}
	m.faces.swap(faces);
	return true;
}

// Reads the chunks of a mesh. Returns false if there is anything that cannot be converted safely.
inline bool parse(const uint8_t * p, size_t size, uint32_t vertices, uint32_t faces, Mesh & mesh, Array<Chunk> & out)
{
	size_t at = 0;
	while (at + 8 <= size)
	{
		Chunk c;
		c.id = get32(p + at);
		const uint32_t raw = get32(p + at + 4);
		const size_t len = raw & 0x7fffffff;
		c.container = (raw & 0x80000000u) != 0;
		c.channel = -1;
		at += 8;
		if (len > size - at)
			return false;
		const uint8_t * d = p + at;
		at += len;

		Channel ch;
		ch.type = Channel::COPY;
		ch.kind = PER_VERTEX;
		ch.stride = 0;
		switch (c.id)
		{
			case 0x1f: case 0x28: case 0x29: case 0x2a: case 0x30: case 0x0c: // header, materials, shaders, textures, text
				break;
			case 0x02: case 0x03: // positions and normals
				if (len != vertices * 12u) return false;
				break;
			case 0x20: ch.kind = PER_FACE; ch.stride = 32; break;
			case 0x22: ch.stride = 4; break; // shade indices
			case 0x38: case 0x48: // material pass, texture stage
				if (!parse(d, len, vertices, faces, mesh, c.children)) return false;
				break;
			case 0x39: if (len != 4) ch.stride = 4; break;                               // vertex materials
			case 0x3a: case 0x49: if (len != 4) { ch.kind = PER_FACE; ch.stride = 4; } break; // shaders, textures
			case 0x3b: case 0x3c: case 0x3e: ch.type = Channel::COLORS; ch.stride = 4; break;
			case 0x4a: ch.type = Channel::FLOATS; ch.stride = 8; break;
			case 0x90: continue; // tree for collision tests, the game builds a new one
			default:
				return false; // skins, collision trees, prelit materials and everything unknown
		}
		if (ch.stride)
		{
			if (len != (ch.kind == PER_FACE ? faces : vertices) * ch.stride)
				return false;
			ch.data.assign(d, d + len);
			c.channel = (int)mesh.channels.size();
			mesh.channels.push_back(std::move(ch));
		}
		else if (c.id != 0x38 && c.id != 0x48)
			c.data.assign(d, d + len);
		out.push_back(std::move(c));
	}
	return at == size;
}

inline void write(const Array<Chunk> & chunks, const Mesh & mesh, Bytes & out)
{
	for (size_t i = 0; i < chunks.size(); ++i)
	{
		const Chunk & c = chunks[i];
		const size_t start = out.size();
		out.resize(start + 8);
		if (!c.children.empty())
			write(c.children, mesh, out);
		else
		{
			const Bytes & d = c.channel >= 0 ? mesh.channels[c.channel].data : c.data;
			out.insert(out.end(), d.begin(), d.end());
		}
		put32(&out[start], c.id);
		put32(&out[start + 4], (uint32_t)(out.size() - start - 8) | (c.container ? 0x80000000u : 0u));
	}
}

// Panels of flags, banners and tarps, see cloth.h and clothpanel.h.
inline bool isClothPanel(const Mesh & m, const Array<Chunk> & chunks)
{
	if (m.pos.size() > 40 || m.faces.size() > 16)
		return false;
	std::string name, texture;
	for (size_t i = 0; i < chunks.size(); ++i)
	{
		if (chunks[i].id == 0x30)
			for (size_t c = 0; c < chunks[i].data.size(); ++c)
				texture += chunks[i].data[c] ? (char)chunks[i].data[c] : ' ';
		if (chunks[i].id == 0x1f && chunks[i].data.size() >= 24)
			name.assign((const char *)&chunks[i].data[8], strnlen((const char *)&chunks[i].data[8], 16));
	}
	if (clothpanel::kindOf(name.c_str(), texture.c_str()) == clothpanel::NONE)
		return false;
	static_assert(sizeof(Vec) == 12, "x, y and z");
	clothpanel::Panel panel;
	return clothpanel::find(&m.pos[0].x, m.pos.size(), panel);
}

// data: the content of a W3D_CHUNK_MESH. Returns false and leaves the data alone if the mesh is not changed.
inline bool process(Bytes & data, const Limits & lim = Limits())
{
	const size_t headerSize = 116;
	if (data.size() < 8 + headerSize || get32(&data[0]) != 0x1f || (get32(&data[4]) & 0x7fffffff) != headerSize)
		return false;
	const uint32_t faceCount = get32(&data[8 + 40]), vertexCount = get32(&data[8 + 44]);
	const uint32_t geometry = get32(&data[8 + 4]) & 0x00ff0000u;
	if (geometry != 0 || faceCount == 0 || vertexCount == 0 || vertexCount > lim.maxVertices)
		return false; // skins and pictures that turn to the camera

	Mesh mesh;
	Array<Chunk> chunks;
	if (!parse(&data[0], data.size(), vertexCount, faceCount, mesh, chunks))
		return false;
	Chunk * header = nullptr, * positions = nullptr, * normals = nullptr;
	int triangles = -1, shade = -1;
	for (size_t i = 0; i < chunks.size(); ++i)
	{
		if (chunks[i].id == 0x1f) header = &chunks[i];
		else if (chunks[i].id == 0x02) positions = &chunks[i];
		else if (chunks[i].id == 0x03) normals = &chunks[i];
		else if (chunks[i].id == 0x20) triangles = chunks[i].channel;
		else if (chunks[i].id == 0x22) shade = chunks[i].channel;
	}
	if (!header || !positions || !normals || triangles < 0)
		return false;
	mesh.pos.resize(vertexCount);
	mesh.normal.resize(vertexCount);
	memcpy(&mesh.pos[0], &positions->data[0], vertexCount * 12);
	memcpy(&mesh.normal[0], &normals->data[0], vertexCount * 12);
	mesh.faces.resize(faceCount);
	for (uint32_t f = 0; f < faceCount; ++f)
		for (int c = 0; c < 3; ++c)
			if ((mesh.faces[f].v[c] = get32(&mesh.channels[triangles].data[f * 32 + c * 4])) >= vertexCount)
				return false;

	bool changed = false;
	const bool cloth = isClothPanel(mesh, chunks);
	for (int i = 0; i < 2 && cloth; ++i)
		changed = subdivide(mesh, lim, true) || changed;
	for (int i = 0; i < lim.passes && !cloth && subdivide(mesh, lim); ++i)
		changed = true;
	if (!changed)
		return false;

	const uint32_t newFaces = (uint32_t)mesh.faces.size(), newVertices = (uint32_t)mesh.pos.size();
	Bytes & tri = mesh.channels[triangles].data;
	for (uint32_t f = 0; f < newFaces; ++f)
	{
		uint8_t * t = &tri[f * 32];
		const uint32_t * v = mesh.faces[f].v;
		memcpy(t, v, 12);
		const Vec n = unit(cross(mesh.pos[v[1]] - mesh.pos[v[0]], mesh.pos[v[2]] - mesh.pos[v[0]]));
		if (dot(n, n) > 0.5f)
		{
			const float plane[4] = { n.x, n.y, n.z, dot(n, mesh.pos[v[0]]) };
			memcpy(t + 16, plane, 16);
		}
	}
	if (shade >= 0)
		for (uint32_t v = vertexCount; v < newVertices; ++v)
			put32(&mesh.channels[shade].data[v * 4], v);
	positions->data.resize(newVertices * 12);
	normals->data.resize(newVertices * 12);
	memcpy(&positions->data[0], &mesh.pos[0], newVertices * 12);
	memcpy(&normals->data[0], &mesh.normal[0], newVertices * 12);

	// Numbers and bounds
	uint8_t * h = &header->data[0];
	put32(h + 40, newFaces);
	put32(h + 44, newVertices);
	float bounds[10]; // min, max, center, radius
	memcpy(bounds, h + 76, 40);
	for (uint32_t v = vertexCount; v < newVertices; ++v)
	{
		const float p[3] = { mesh.pos[v].x, mesh.pos[v].y, mesh.pos[v].z };
		for (int i = 0; i < 3; ++i)
		{
			if (p[i] < bounds[i]) bounds[i] = p[i];
			if (p[i] > bounds[3 + i]) bounds[3 + i] = p[i];
		}
		const float r = length(mesh.pos[v] - Vec(bounds[6], bounds[7], bounds[8]));
		if (r > bounds[9]) bounds[9] = r;
	}
	memcpy(h + 76, bounds, 40);

	Bytes result;
	result.reserve(data.size() * 2);
	write(chunks, mesh, result);
	data.swap(result);
	return true;
}

} // namespace modelsmooth
