// Definitive Edition: breaks the model of a building into pieces that can fall down, see Breaker.h.

#include "Definitive/Physics/Breaker.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <queue>
#include <unordered_map>

namespace Definitive::Physics
{

namespace
{

Vec operator+(const Vec& a, const Vec& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec operator-(const Vec& a, const Vec& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
Vec operator*(const Vec& a, float f) { return { a.x * f, a.y * f, a.z * f }; }
float dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(const Vec& a, const Vec& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
float length(const Vec& a) { return std::sqrt(dot(a, a)); }
Vec normal(const Vec& a) { const float l = length(a); return l > 1e-12f ? a * (1.0f / l) : Vec { 0.0f, 0.0f, 1.0f }; }

struct Box
{
	Vec low { 1e30f, 1e30f, 1e30f }, high { -1e30f, -1e30f, -1e30f };
	void add(const Vec& p)
	{
		low = { std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z) };
		high = { std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z) };
	}
	Vec size() const { return high - low; }
	float diagonal() const { return length(size()); }
};

struct Random
{
	std::uint32_t state;
	std::uint32_t next() { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
	float real() { return static_cast<float>(next() & 0xffffff) / 16777216.0f; }
	float real(float a, float b) { return a + (b - a) * real(); }
};

struct Triangle
{
	std::uint32_t v[3];
	int part;
	int component = -1;
	float wall = 0.0f;	// thickness behind this surface
	bool open = true;	// nothing behind it, the inner side has to be made
};

struct Component
{
	Box box;
	float area = 0.0f;
	int triangles = 0;
	bool split = false, out = false;
};

/// Something that is not cut any further: a whole stone or a small triangle of a wall.
struct Atom
{
	Vec centre {};
	float area = 0.0f;
	int chunk = -1;
};

struct CellKey
{
	std::int64_t value;
	bool operator==(const CellKey& o) const { return value == o.value; }
};

struct CellHash
{
	std::size_t operator()(const CellKey& k) const
	{
		std::uint64_t h = static_cast<std::uint64_t>(k.value) * 0x9e3779b97f4a7c15ull;
		return static_cast<std::size_t>(h ^ (h >> 32));
	}
};

CellKey cellOf(const Vec& p, float size)
{
	const auto part = [size](float x) { return static_cast<std::int64_t>(std::floor(x / size)) & 0x1fffff; };
	return { part(p.x) | part(p.y) << 21 | part(p.z) << 42 };
}

int findRoot(std::vector<int>& up, int i)
{
	while (up[i] != i)
		i = up[i] = up[up[i]];
	return i;
}

BreakVertex middle(const BreakVertex& a, const BreakVertex& b)
{
	const auto mix = [](std::uint32_t x, std::uint32_t y) { return ((x ^ y) & 0xfefefefeu) / 2 + (x & y); };
	BreakVertex m;
	m.position = (a.position + b.position) * 0.5f;
	m.normal = normal(a.normal + b.normal);
	m.u = 0.5f * (a.u + b.u);
	m.v = 0.5f * (a.v + b.v);
	m.u2 = 0.5f * (a.u2 + b.u2);
	m.v2 = 0.5f * (a.v2 + b.v2);
	m.colour = mix(a.colour, b.colour);
	return m;
}

class Break
{
public:
	Break(const std::vector<BreakPart>& parts, const BreakSettings& settings) : in(parts), set(settings), random { settings.seed * 2654435761u | 1u } {}

	std::vector<Chunk> run()
	{
		collect();
		if (triangles.empty())
			return {};
		findComponents();
		choose();
		cut();
		makeAtoms();
		if (atoms.empty())
			return {};
		measureWalls();
		connect();
		grow();
		return build();
	}

private:
	const std::vector<BreakPart>& in;
	const BreakSettings set;
	Random random;
	std::vector<BreakVertex> vertices;
	std::vector<int> partOfVertex;
	std::vector<std::uint32_t> welded; // number of the place of a vertex, equal for vertices at the same place
	std::vector<Triangle> triangles;
	std::vector<Component> components;
	std::vector<int> atomOfTriangle;
	std::vector<Atom> atoms;
	std::vector<std::vector<int>> cellsOfAtom, atomsOfCell;
	std::vector<Vec> cellCentre;
	std::vector<Vec> seeds;
	float size = 10.0f; // of a piece
	int wanted = 40;

	float areaOf(const Triangle& t) const
	{
		return 0.5f * length(cross(vertices[t.v[1]].position - vertices[t.v[0]].position, vertices[t.v[2]].position - vertices[t.v[0]].position));
	}

	void collect()
	{
		for (std::size_t p = 0; p < in.size(); ++p)
		{
			const std::uint32_t base = static_cast<std::uint32_t>(vertices.size());
			vertices.insert(vertices.end(), in[p].vertices.begin(), in[p].vertices.end());
			partOfVertex.resize(vertices.size(), static_cast<int>(p));
			for (std::size_t i = 0; i + 2 < in[p].indices.size(); i += 3)
			{
				const Triangle t { { base + in[p].indices[i], base + in[p].indices[i + 1], base + in[p].indices[i + 2] }, static_cast<int>(p) };
				if (std::max({ t.v[0], t.v[1], t.v[2] }) < vertices.size() && areaOf(t) > 1e-5f)
					triangles.push_back(t);
			}
		}
	}

	void weld()
	{
		std::unordered_map<CellKey, std::uint32_t, CellHash> places;
		places.reserve(vertices.size());
		welded.resize(vertices.size());
		for (std::size_t i = 0; i < vertices.size(); ++i)
			welded[i] = places.emplace(cellOf(vertices[i].position, 0.01f), static_cast<std::uint32_t>(places.size())).first->second;
	}

	void findComponents()
	{
		weld();
		// Together is what shares a place within one surface.
		std::unordered_map<std::uint64_t, int> first;
		first.reserve(vertices.size());
		std::vector<int> up(triangles.size());
		std::iota(up.begin(), up.end(), 0);
		for (std::size_t i = 0; i < triangles.size(); ++i)
			for (const std::uint32_t v : triangles[i].v)
			{
				const auto [at, fresh] = first.emplace(static_cast<std::uint64_t>(triangles[i].part) << 32 | welded[v], static_cast<int>(i));
				if (!fresh)
					up[findRoot(up, static_cast<int>(i))] = findRoot(up, at->second);
			}
		std::vector<int> number(triangles.size(), -1);
		for (std::size_t i = 0; i < triangles.size(); ++i)
		{
			int& n = number[findRoot(up, static_cast<int>(i))];
			if (n < 0)
			{
				n = static_cast<int>(components.size());
				components.emplace_back();
			}
			Component& c = components[n];
			triangles[i].component = n;
			for (const std::uint32_t v : triangles[i].v)
				c.box.add(vertices[v].position);
			c.area += areaOf(triangles[i]);
			++c.triangles;
		}
	}

	void choose()
	{
		// What lies on the ground stays there: plates, painted ground, stones of older damage.
		float area = 0.0f;
		for (Component& c : components)
		{
			c.out = c.box.high.z < set.ground;
			if (!c.out)
				area += std::min(c.area, 4.0f * c.box.diagonal() * c.box.diagonal());
		}
		// Many small stones have a lot of surface but no more pieces than the wall they are in.
		Box all;
		for (const Component& c : components)
			if (!c.out)
			{
				all.add(c.box.low);
				all.add(c.box.high);
			}
		const Vec s = all.size();
		const float outside = 2.0f * (s.x + s.y) * s.z + s.x * s.y;
		area = std::min(area, 2.0f * outside);
		wanted = std::clamp(static_cast<int>(area / 170.0f), set.fewest, set.most);
		size = std::clamp(std::sqrt(area / (1.6f * static_cast<float>(wanted))), 3.0f, 40.0f);
		for (Component& c : components)
			c.split = c.box.diagonal() > 1.35f * size;
	}

	/// Big triangles of surfaces that break are halved at their longest edge. Both neighbours halve the same edge, so no gaps come up.
	void cut()
	{
		const float most = std::max(size * 0.36f, 1.2f), most2 = most * most;
		std::size_t added = 0;
		const std::size_t limit = static_cast<std::size_t>(std::max(set.mostTriangles, 0));
		std::vector<Triangle> done;
		done.reserve(triangles.size() * 2);
		std::vector<Triangle> open;
		for (const Triangle& whole : triangles)
		{
			const Component& c = components[whole.component];
			if (c.out)
				continue;
			if (!c.split)
			{
				done.push_back(whole);
				continue;
			}
			open.push_back(whole);
			while (!open.empty())
			{
				Triangle t = open.back();
				open.pop_back();
				float longest = 0.0f;
				int edge = 0;
				for (int i = 0; i < 3; ++i)
				{
					const Vec d = vertices[t.v[(i + 1) % 3]].position - vertices[t.v[i]].position;
					if (const float l = dot(d, d); l > longest * 1.0001f)
					{
						longest = l;
						edge = i;
					}
				}
				if (longest <= most2 || added >= limit)
				{
					done.push_back(t);
					continue;
				}
				const std::uint32_t a = t.v[edge], b = t.v[(edge + 1) % 3], far = t.v[(edge + 2) % 3], m = static_cast<std::uint32_t>(vertices.size());
				vertices.push_back(middle(vertices[a], vertices[b]));
				partOfVertex.push_back(t.part);
				Triangle one = t, two = t;
				one.v[0] = a, one.v[1] = m, one.v[2] = far;
				two.v[0] = m, two.v[1] = b, two.v[2] = far;
				open.push_back(one);
				open.push_back(two);
				++added;
			}
		}
		triangles.swap(done);
		weld();
	}

	void makeAtoms()
	{
		std::vector<int> whole(components.size(), -1);
		atomOfTriangle.resize(triangles.size());
		for (std::size_t i = 0; i < triangles.size(); ++i)
		{
			const Triangle& t = triangles[i];
			int a = components[t.component].split ? -1 : whole[t.component];
			if (a < 0)
			{
				a = static_cast<int>(atoms.size());
				atoms.emplace_back();
				if (!components[t.component].split)
					whole[t.component] = a;
			}
			atomOfTriangle[i] = a;
			const float area = areaOf(t);
			atoms[a].area += area;
			atoms[a].centre = atoms[a].centre + (vertices[t.v[0]].position + vertices[t.v[1]].position + vertices[t.v[2]].position) * (area / 3.0f);
		}
		for (Atom& a : atoms)
			a.centre = a.centre * (1.0f / std::max(a.area, 1e-9f));
	}

	/// Walls that have a back already must not get a second one, it would stick out at the front.
	void measureWalls()
	{
		const float most = 2.5f * set.wall, cell = std::max(most, size * 0.36f);
		struct Place { Vec at, facing; };
		std::vector<Place> places(triangles.size());
		std::unordered_map<CellKey, std::vector<int>, CellHash> inCell;
		for (std::size_t i = 0; i < triangles.size(); ++i)
		{
			const Triangle& t = triangles[i];
			const Vec a = vertices[t.v[0]].position, b = vertices[t.v[1]].position, c = vertices[t.v[2]].position;
			places[i] = { (a + b + c) * (1.0f / 3.0f), normal(cross(b - a, c - a)) };
			if (components[t.component].split)
				inCell[cellOf(places[i].at, cell)].push_back(static_cast<int>(i));
		}
		for (std::size_t i = 0; i < triangles.size(); ++i)
		{
			Triangle& t = triangles[i];
			t.wall = set.wall;
			if (!components[t.component].split)
				continue;
			const Place& me = places[i];
			float nearest = most;
			for (int x = -1; x <= 1; ++x)
				for (int y = -1; y <= 1; ++y)
					for (int z = -1; z <= 1; ++z)
					{
						const auto found = inCell.find(cellOf(me.at + Vec { x * cell, y * cell, z * cell }, cell));
						if (found == inCell.end())
							continue;
						for (const int k : found->second)
						{
							if (dot(places[k].facing, me.facing) > -0.6f)
								continue;
							const Vec way = places[k].at - me.at;
							const float behind = -dot(way, me.facing);
							if (behind > 0.02f && behind < nearest && length(way + me.facing * behind) < 0.5f * cell)
								nearest = behind;
						}
					}
			if (nearest < most)
			{
				t.wall = 0.52f * nearest; // the other side does the same, they meet in the middle
				t.open = false;
			}
		}
	}

	/// Atoms hang together through the small cells of space they have points in.
	void connect()
	{
		const float cell = std::clamp(size * 0.2f, 0.8f, 3.0f), reach = 0.22f * cell;
		std::unordered_map<CellKey, int, CellHash> numbers;
		cellsOfAtom.resize(atoms.size());
		for (std::size_t i = 0; i < triangles.size(); ++i)
		{
			std::vector<int>& mine = cellsOfAtom[atomOfTriangle[i]];
			const Triangle& t = triangles[i];
			for (int k = 0; k < 4; ++k)
			{
				const Vec p = k < 3 ? vertices[t.v[k]].position : (vertices[t.v[0]].position + vertices[t.v[1]].position + vertices[t.v[2]].position) * (1.0f / 3.0f);
				for (int side = 0; side < 8; ++side)
				{
					const Vec q { p.x + (side & 1 ? reach : -reach), p.y + (side & 2 ? reach : -reach), p.z + (side & 4 ? reach : -reach) };
					const auto [at, fresh] = numbers.emplace(cellOf(q, cell), static_cast<int>(atomsOfCell.size()));
					if (fresh)
					{
						atomsOfCell.emplace_back();
						cellCentre.push_back({ (std::floor(q.x / cell) + 0.5f) * cell, (std::floor(q.y / cell) + 0.5f) * cell, (std::floor(q.z / cell) + 0.5f) * cell });
					}
					if (std::find(mine.begin(), mine.end(), at->second) == mine.end())
						mine.push_back(at->second);
				}
			}
		}
		for (std::size_t a = 0; a < atoms.size(); ++a)
			for (const int c : cellsOfAtom[a])
				atomsOfCell[c].push_back(static_cast<int>(a));
	}

	void plantSeeds(std::vector<int>& at)
	{
		// Evenly spread: of some random places the one that is farthest away from all others.
		std::vector<float> sum(atoms.size());
		float total = 0.0f;
		for (std::size_t i = 0; i < atoms.size(); ++i)
			sum[i] = total += std::min(atoms[i].area, size * size);
		const auto pick = [&]() { return static_cast<int>(std::min<std::size_t>(std::lower_bound(sum.begin(), sum.end(), random.real() * total) - sum.begin(), atoms.size() - 1)); };
		const int tries = 14;
		for (int n = 0; n < wanted; ++n)
		{
			int best = -1;
			float farthest = -1.0f;
			for (int k = 0; k < tries; ++k)
			{
				const int a = pick();
				float nearest = 1e30f;
				for (const int s : at)
				{
					const Vec d = atoms[s].centre - atoms[a].centre;
					nearest = std::min(nearest, dot(d, d));
				}
				if (nearest > farthest)
				{
					farthest = nearest;
					best = a;
				}
			}
			if (best < 0 || farthest < 0.01f)
				break;
			at.push_back(best);
		}
	}

	void grow()
	{
		std::vector<int> start;
		plantSeeds(start);
		std::vector<float> rough(atoms.size()); // makes the borders irregular
		for (float& r : rough)
			r = random.real(0.6f, 1.5f);
		std::vector<float> reached(atoms.size(), std::numeric_limits<float>::infinity());
		std::vector<float> cellReached(atomsOfCell.size(), std::numeric_limits<float>::infinity());
		int chunks = 0;
		using Entry = std::pair<float, int>;
		std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
		const auto spread = [&]()
		{
			while (!queue.empty())
			{
				const auto [way, a] = queue.top();
				queue.pop();
				if (way > reached[a])
					continue;
				for (const int c : cellsOfAtom[a])
				{
					const float toCell = way + 0.5f * length(cellCentre[c] - atoms[a].centre) * rough[a];
					if (toCell >= cellReached[c])
						continue;
					cellReached[c] = toCell;
					for (const int b : atomsOfCell[c])
					{
						const float next = toCell + 0.5f * length(atoms[b].centre - cellCentre[c]) * rough[b] + 0.05f * size;
						if (next < reached[b])
						{
							reached[b] = next;
							atoms[b].chunk = atoms[a].chunk;
							queue.push({ next, b });
						}
					}
				}
			}
		};
		for (const int a : start)
		{
			atoms[a].chunk = chunks++;
			reached[a] = 0.0f;
			queue.push({ 0.0f, a });
		}
		spread();

		// Things that touch nothing: big ones become pieces of their own, small ones go with the nearest piece.
		std::vector<Vec> centre(chunks);
		std::vector<float> weight(chunks, 0.0f);
		for (const Atom& a : atoms)
			if (a.chunk >= 0)
			{
				centre[a.chunk] = centre[a.chunk] + a.centre * a.area;
				weight[a.chunk] += a.area;
			}
		for (int i = 0; i < chunks; ++i)
			centre[i] = centre[i] * (1.0f / std::max(weight[i], 1e-9f));
		const int room = chunks + std::max(set.most / 3, 8);
		std::vector<int> alone;
		for (std::size_t i = 0; i < atoms.size(); ++i)
			if (atoms[i].chunk < 0)
				alone.push_back(static_cast<int>(i));
		std::sort(alone.begin(), alone.end(), [&](int a, int b) { return atoms[a].area > atoms[b].area || (atoms[a].area == atoms[b].area && a < b); });
		for (const int a : alone)
		{
			if (atoms[a].chunk >= 0)
				continue;
			if (chunks < room && atoms[a].area > 0.15f * size * size)
			{
				atoms[a].chunk = chunks++;
				reached[a] = 0.0f;
				queue.push({ 0.0f, a });
				spread();
				continue;
			}
			float nearest = 1e30f;
			int chosen = 0;
			for (std::size_t i = 0; i < centre.size(); ++i)
			{
				const Vec d = centre[i] - atoms[a].centre;
				if (const float l = dot(d, d); l < nearest)
				{
					nearest = l;
					chosen = static_cast<int>(i);
				}
			}
			atoms[a].chunk = chosen;
			reached[a] = 0.0f;
			queue.push({ 0.0f, a });
			spread();
		}
		count = chunks;
	}

	int count = 0;

	struct Edge
	{
		std::uint32_t a, b; // vertices in the direction of the triangle
		int uses = 0;
	};

	/// The inner side and the broken rim for the surfaces that were cut.
	void thicken(const std::vector<int>& mine, ChunkPart& broken, const Vec& centre) const
	{
		struct Inside { Vec facing {}; float wall = 1e30f; };
		std::unordered_map<std::uint32_t, Inside> facing;
		std::unordered_map<std::uint64_t, Edge> edges;
		for (const int i : mine)
		{
			const Triangle& t = triangles[i];
			if (!components[t.component].split || in[t.part].thin)
				continue;
			const Vec n = cross(vertices[t.v[1]].position - vertices[t.v[0]].position, vertices[t.v[2]].position - vertices[t.v[0]].position);
			for (int k = 0; k < 3; ++k)
			{
				Inside& f = facing[welded[t.v[k]]];
				f.facing = f.facing + n;
				f.wall = std::min(f.wall, t.wall);
				const std::uint32_t a = t.v[k], b = t.v[(k + 1) % 3], wa = welded[a], wb = welded[b];
				Edge& e = edges[static_cast<std::uint64_t>(std::min(wa, wb)) << 32 | std::max(wa, wb)];
				if (e.uses++ == 0)
				{
					e.a = a;
					e.b = b;
				}
			}
		}
		if (facing.empty())
			return;
		const auto inner = [&](std::uint32_t v) { const Inside& f = facing.at(welded[v]); return vertices[v].position - normal(f.facing) * f.wall; };
		const auto add = [&](const Vec& a, const Vec& b, const Vec& c)
		{
			if (broken.vertices.size() + 3 > 65000)
				return;
			const Vec n = normal(cross(b - a, c - a));
			const float x = std::fabs(n.x), y = std::fabs(n.y), z = std::fabs(n.z);
			for (const Vec& p : { a, b, c })
			{
				BreakVertex v;
				v.position = p - centre;
				v.normal = n;
				v.u = v.u2 = (z >= x && z >= y ? p.x : x >= y ? p.y : p.x) / set.broken;
				v.v = v.v2 = (z >= x && z >= y ? p.y : p.z) / set.broken;
				broken.indices.push_back(static_cast<std::uint16_t>(broken.vertices.size()));
				broken.vertices.push_back(v);
			}
		};
		for (const int i : mine)
		{
			const Triangle& t = triangles[i];
			if (components[t.component].split && t.open && !in[t.part].thin)
				add(inner(t.v[0]), inner(t.v[2]), inner(t.v[1]));
		}
		for (const auto& [key, e] : edges)
			if (e.uses == 1)
			{
				const Vec a = vertices[e.a].position, b = vertices[e.b].position, c = inner(e.b), d = inner(e.a);
				add(b, a, d);
				add(b, d, c);
			}
	}

	std::vector<Chunk> build()
	{
		std::vector<std::vector<int>> mine(count);
		for (std::size_t i = 0; i < triangles.size(); ++i)
			mine[atoms[atomOfTriangle[i]].chunk].push_back(static_cast<int>(i));

		std::vector<Chunk> result;
		result.reserve(count);
		std::vector<int> local(vertices.size(), -1);
		for (const std::vector<int>& list : mine)
		{
			if (list.empty())
				continue;
			Chunk chunk;
			Vec sum {};
			std::array<float, 16> stuff {};
			for (const int i : list)
			{
				const Triangle& t = triangles[i];
				const float area = areaOf(t);
				chunk.area += area;
				sum = sum + (vertices[t.v[0]].position + vertices[t.v[1]].position + vertices[t.v[2]].position) * (area / 3.0f);
				stuff[static_cast<int>(in[t.part].stuff) & 15] += area;
			}
			if (chunk.area < 0.02f)
				continue;
			chunk.centre = sum * (1.0f / chunk.area);
			chunk.stuff = static_cast<Material>(std::max_element(stuff.begin(), stuff.end()) - stuff.begin());

			std::vector<std::uint32_t> used;
			ChunkPart* part = nullptr;
			int last = -1;
			for (const int i : list) // in the order of the surfaces
			{
				const Triangle& t = triangles[i];
				if (!part || t.part != last || part->vertices.size() + 3 > 65000)
				{
					const int look = in[t.part].look;
					part = nullptr;
					for (ChunkPart& p : chunk.parts)
						if (p.look == look && p.vertices.size() + 3 <= 65000)
							part = &p;
					if (!part)
					{
						chunk.parts.emplace_back();
						part = &chunk.parts.back();
						part->look = look;
					}
					for (const std::uint32_t v : used)
						local[v] = -1;
					used.clear();
					last = t.part;
				}
				for (const std::uint32_t v : t.v)
				{
					if (local[v] < 0)
					{
						local[v] = static_cast<int>(part->vertices.size());
						used.push_back(v);
						BreakVertex copy = vertices[v];
						copy.position = copy.position - chunk.centre;
						part->vertices.push_back(copy);
					}
					part->indices.push_back(static_cast<std::uint16_t>(local[v]));
				}
			}
			for (const std::uint32_t v : used)
				local[v] = -1;

			if (chunk.stuff != Material::Cloth)
			{
				ChunkPart broken;
				broken.look = LOOK_BROKEN;
				thicken(list, broken, chunk.centre);
				if (!broken.indices.empty())
					chunk.parts.push_back(std::move(broken));
			}
			outline(chunk);
			result.push_back(std::move(chunk));
		}
		return result;
	}

	static void outline(Chunk& chunk)
	{
		// The farthest points in many directions are enough for the hull.
		std::vector<Vec> directions;
		for (int x = -2; x <= 2; ++x)
			for (int y = -2; y <= 2; ++y)
				for (int z = -2; z <= 2; ++z)
					if (std::max({ std::abs(x), std::abs(y), std::abs(z) }) == 2 && (x * y * z != 0 || (x == 0) + (y == 0) + (z == 0) == 2))
						directions.push_back(normal({ static_cast<float>(x), static_cast<float>(y), static_cast<float>(z) }));
		std::vector<float> best(directions.size(), -1e30f);
		std::vector<Vec> far(directions.size());
		Box box;
		float radius2 = 0.0f;
		for (const ChunkPart& part : chunk.parts)
			for (const BreakVertex& v : part.vertices)
			{
				box.add(v.position);
				radius2 = std::max(radius2, dot(v.position, v.position));
				for (std::size_t i = 0; i < directions.size(); ++i)
					if (const float d = dot(directions[i], v.position); d > best[i])
					{
						best[i] = d;
						far[i] = v.position;
					}
			}
		for (std::size_t i = 0; i < far.size(); ++i)
		{
			bool known = false;
			for (std::size_t k = 0; k < i && !known; ++k)
				known = length(far[i] - far[k]) < 0.02f;
			if (!known)
				chunk.points.insert(chunk.points.end(), { far[i].x, far[i].y, far[i].z });
		}
		chunk.low = box.low;
		chunk.high = box.high;
		chunk.radius = std::sqrt(radius2);
	}
};

}

std::vector<Chunk> breakUp(const std::vector<BreakPart>& parts, const BreakSettings& settings)
{
	return Break(parts, settings).run();
}

}
