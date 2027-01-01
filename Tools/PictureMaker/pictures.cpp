// Zero Hour LAN: makes the player's own button pictures and portraits larger and removes the pixels.
// The program contains no pictures. It reads them from the installed game and writes ZHLan\Pictures.zhlan on this computer.
// Usage: ZHLanPictures.exe <game folder> [-sse]      Exit code 0 = file written
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "names.h"

typedef unsigned char u8;
typedef std::vector<u8> Bytes;
typedef std::vector<float> Floats;
void convSSE(const float*, int, float*, int, int, int, int, const float*, const float*);
void convAVX(const float*, int, float*, int, int, int, int, const float*, const float*);
static decltype(&convSSE) conv = convSSE;

static std::string lower(std::string s) { for (char& c : s) { c = (char)tolower((u8)c); if (c == '/') c = '\\'; } return s; }
static unsigned be(const u8* p) { return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

// ---- archives ----
struct Entry { std::wstring archive; unsigned offset, size; };
static std::map<std::string, Entry> g_files; // the first archive wins, as in the game
static bool readAt(const std::wstring& path, unsigned long long at, void* to, unsigned n)
{
	FILE* f = _wfopen(path.c_str(), L"rb");
	if (!f) return false;
	const bool ok = _fseeki64(f, at, SEEK_SET) == 0 && fread(to, 1, n, f) == n;
	fclose(f);
	return ok;
}
static void addArchive(const std::wstring& path)
{
	u8 h[16];
	if (!readAt(path, 0, h, 16) || memcmp(h, "BIG", 3)) return;
	const unsigned n = be(h + 8), first = be(h + 12);
	if (first < 16 || first > 64u << 20) return;
	Bytes t(first);
	if (!readAt(path, 0, t.data(), first)) return;
	size_t p = 16;
	for (unsigned i = 0; i < n && p + 9 < t.size(); ++i)
	{
		const u8* e = (const u8*)memchr(&t[p + 8], 0, t.size() - p - 8);
		if (!e) return;
		const Entry x = { path, be(&t[p]), be(&t[p + 4]) };
		g_files.insert(std::make_pair(lower((const char*)&t[p + 8]), x));
		p = e - t.data() + 1;
	}
}
static void addFolder(const std::wstring& dir)
{
	std::map<std::wstring, std::wstring> names;
	WIN32_FIND_DATAW d;
	HANDLE f = FindFirstFileW((dir + L"\\*.big").c_str(), &d);
	if (f == INVALID_HANDLE_VALUE) return;
	do { std::wstring k = d.cFileName; for (wchar_t& c : k) c = (wchar_t)towlower(c); names[k] = d.cFileName; } while (FindNextFileW(f, &d));
	FindClose(f);
	for (auto& n : names) addArchive(dir + L"\\" + n.second);
}
static bool load(const std::string& name, Bytes& b)
{
	auto i = g_files.find(name);
	if (i == g_files.end() || i->second.size == 0 || i->second.size > 256u << 20) return false;
	b.resize(i->second.size);
	return readAt(i->second.archive, i->second.offset, b.data(), i->second.size);
}

// ---- pictures: planes with 3 colors, 0..1 ----
struct Picture { int w = 0, h = 0; Floats p; float* at(int c, int y) { return &p[(size_t)(c * h + y) * w]; } };
static bool decodeTGA(const Bytes& b, Picture& o)
{
	if (b.size() < 18 || b[1] != 0 || b[2] != 2 || (b[16] != 24 && b[16] != 32)) return false;
	const int n = b[16] / 8; o.w = b[12] | b[13] << 8; o.h = b[14] | b[15] << 8;
	if (o.w < 1 || o.h < 1 || b.size() < 18 + b[0] + (size_t)o.w * o.h * n) return false;
	const u8* s = &b[18 + b[0]];
	o.p.resize((size_t)o.w * o.h * 3);
	for (int y = 0; y < o.h; ++y)
		for (int x = 0; x < o.w; ++x, s += n)
			for (int c = 0; c < 3; ++c) o.at(c, b[17] & 0x20 ? y : o.h - 1 - y)[x] = s[2 - c] / 255.f;
	return true;
}
static double lanczos(double x) { x = fabs(x); if (x < 1e-6) return 1; if (x >= 3) return 0; const double a = 3.14159265358979 * x; return 3 * sin(a) * sin(a / 3) / (a * a); }
static void resizeLine(const float* s, int n, int step, float* d, int m, int dstep)
{
	const double r = (double)n / m, f = std::max(1.0, r);
	for (int i = 0; i < m; ++i)
	{
		const double c = (i + .5) * r - .5; double sum = 0, v = 0;
		for (int k = (int)ceil(c - 3 * f); k <= (int)floor(c + 3 * f); ++k) { const double q = lanczos((k - c) / f); sum += q; v += q * s[std::min(n - 1, std::max(0, k)) * step]; }
		d[i * dstep] = (float)(v / sum);
	}
}
static Picture resize(Picture& a, int w, int h)
{
	if (a.w == w && a.h == h) return a;
	Picture t, o; t.w = w; t.h = a.h; t.p.resize((size_t)w * a.h * 3); o.w = w; o.h = h; o.p.resize((size_t)w * h * 3);
	for (int c = 0; c < 3; ++c) for (int y = 0; y < a.h; ++y) resizeLine(a.at(c, y), a.w, 1, t.at(c, y), w, 1);
	for (int c = 0; c < 3; ++c) for (int x = 0; x < w; ++x) resizeLine(t.at(c, 0) + x, a.h, w, o.at(c, 0) + x, h, w);
	return o;
}

// ---- the network (trained only with own pictures of this project) ----
static Floats g_w;
static bool loadWeights()
{
	HRSRC r = FindResourceA(nullptr, "WEIGHTS", (LPCSTR)RT_RCDATA);
	if (!r) return false;
	const u8* p = (const u8*)LockResource(LoadResource(nullptr, r)); const u8* e = p + SizeofResource(nullptr, r);
	while (p < e) // per tensor: count, scale, 16 bit values
	{
		int n; float s; memcpy(&n, p, 4); memcpy(&s, p + 4, 4); p += 8;
		for (int i = 0; i < n; ++i, p += 2) g_w.push_back(*(const short*)p * s);
	}
	return true;
}
struct Maps // channels with a zero border; room behind every row for the wide loads
{
	int w, h, S; Floats f;
	Maps(int c, int w_, int h_) : w(w_), h(h_), S(w_ + 2 + 48), f((size_t)c * S * (h_ + 2) + 64) {}
	float* c(int i) { return &f[(size_t)i * S * (h + 2)]; }
	float* at(int i, int y) { return c(i) + (y + 1) * S + 1; }
};
static const int C = 40, G = 20, BLOCKS = 10;
static void apply(const float*& w, Maps& in, int ci, float* out, int co) { conv(in.c(0), ci, out, co, in.w, in.h, in.S, w, w + ci * co * 9); w += ci * co * 9 + co; }
static void leaky(Maps& m, int from, int n) { for (int i = from; i < from + n; ++i) for (int y = 0; y < m.h; ++y) { float* p = m.at(i, y); for (int x = 0; x < m.w; ++x) if (p[x] < 0) p[x] *= .2f; } }
static Maps shuffle(Maps& a)
{
	Maps o(C, a.w * 2, a.h * 2);
	for (int c = 0; c < C; ++c) for (int y = 0; y < o.h; ++y) { float* d = o.at(c, y); const float *l = a.at(c * 4 + (y & 1) * 2, y / 2), *r = a.at(c * 4 + (y & 1) * 2 + 1, y / 2); for (int x = 0; x < a.w; ++x) { d[2 * x] = l[x]; d[2 * x + 1] = r[x]; } }
	leaky(o, 0, C);
	return o;
}
static Picture enlarge(Picture& a) // four times larger
{
	const int B = 6; const float* w = g_w.data();
	Maps in(3, a.w + 2 * B, a.h + 2 * B);
	for (int c = 0; c < 3; ++c) for (int y = 0; y < in.h; ++y) for (int x = 0; x < in.w; ++x) in.at(c, y)[x] = a.at(c, std::min(a.h - 1, std::max(0, y - B)))[std::min(a.w - 1, std::max(0, x - B))];
	Maps f(C + 2 * G, in.w, in.h), d(C, in.w, in.h);
	apply(w, in, 3, f.c(0), C);
	const Floats head(f.f.begin(), f.f.begin() + (size_t)C * f.S * (f.h + 2));
	const size_t n = head.size();
	for (int b = 0; b < BLOCKS; ++b)
	{
		apply(w, f, C, f.c(C), G); leaky(f, C, G);
		apply(w, f, C + G, f.c(C + G), G); leaky(f, C + G, G);
		apply(w, f, C + 2 * G, d.c(0), C);
		for (size_t i = 0; i < n; ++i) f.f[i] += .2f * d.f[i];
	}
	apply(w, f, C, d.c(0), C);
	for (size_t i = 0; i < n; ++i) d.f[i] += head[i];
	Maps u(4 * C, d.w, d.h); apply(w, d, C, u.c(0), 4 * C); Maps x2 = shuffle(u);
	Maps v(4 * C, x2.w, x2.h); apply(w, x2, C, v.c(0), 4 * C); Maps x4 = shuffle(v);
	Maps t(C, x4.w, x4.h), r(3, x4.w, x4.h); apply(w, x4, C, t.c(0), C); leaky(t, 0, C); apply(w, t, C, r.c(0), 3);
	Picture o; o.w = a.w * 4; o.h = a.h * 4; o.p.resize((size_t)o.w * o.h * 3);
	for (int c = 0; c < 3; ++c) for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x)
	{
		const float fy = (y + 4 * B + .5f) / 4 - .5f, fx = (x + 4 * B + .5f) / 4 - .5f; const int iy = (int)fy, ix = (int)fx; const float ry = fy - iy, rx = fx - ix;
		const float *p = in.at(c, iy) + ix, *q = in.at(c, iy + 1) + ix;
		o.at(c, y)[x] = (p[0] * (1 - rx) + p[1] * rx) * (1 - ry) + (q[0] * (1 - rx) + q[1] * rx) * ry + r.at(c, y + 4 * B)[x + 4 * B];
	}
	return o;
}

int wmain(int argc, wchar_t** argv)
{
	if (argc < 2) return 2;
	SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
	int id[4]; __cpuid(id, 1);
	if (IsProcessorFeaturePresent(40 /* AVX2 */) && (id[2] >> 12 & 1) && !(argc > 2 && !wcscmp(argv[2], L"-sse"))) conv = convAVX;
	if (!loadWeights()) return 3;
	std::wstring dir = argv[1]; while (!dir.empty() && dir.back() == L'\\') dir.pop_back();
	addArchive(dir + L"\\ZHLan\\AdvancedAI.zhlan"); addFolder(dir); addFolder(dir + L"\\ZH_Generals");

	// where every picture is
	struct Image { std::string name, texture; int l, t, r, b; };
	std::map<std::string, Image> all; std::vector<std::string> inis;
	for (auto& f : g_files) if (f.first.find("data\\ini\\mappedimages\\") == 0 && f.first.find("zhlan") == std::string::npos) inis.push_back(f.first);
	std::stable_partition(inis.begin(), inis.end(), [](const std::string& s) { return s.find("\\handcreated\\") == std::string::npos; }); // these are read last by the game
	for (auto& n : inis)
	{
		Bytes b; if (!load(n, b)) continue; b.push_back('\n');
		Image m; bool in = false; std::string line;
		for (u8 c : b)
		{
			if (c != '\n' && c != '\r') { line += (char)c; continue; }
			char x[128], y[128]; const size_t cut = line.find(';'); if (cut != std::string::npos) line.resize(cut);
			if (sscanf(line.c_str(), " MappedImage %127s", x) == 1) { m = Image(); m.name = x; in = true; }
			else if (in && sscanf(line.c_str(), " Texture = %127s", y) == 1) m.texture = lower(y);
			else if (in && sscanf(line.c_str(), " Coords = Left:%d Top:%d Right:%d Bottom:%d", &m.l, &m.t, &m.r, &m.b) == 4) {}
			else if (in && sscanf(line.c_str(), " %127s", x) == 1 && !_stricmp(x, "End")) { all[lower(m.name)] = m; in = false; }
			line.clear();
		}
	}
	// every language of the game can have its own pictures
	std::set<std::string> textures, languages;
	for (const char* n : NAMES) { auto i = all.find(lower(n)); if (i != all.end()) textures.insert(i->second.texture); }
	for (auto& f : g_files) if (f.first.compare(0, 5, "data\\") == 0) { const size_t e = f.first.find("\\art\\textures\\", 5); if (e != std::string::npos && textures.count(f.first.substr(e + 14))) languages.insert(f.first.substr(5, e - 5)); }
	if (languages.empty()) languages.insert("");
	struct Job { Picture in; Picture out; }; std::vector<Job> jobs; std::map<std::string, int> known;
	std::vector<const char*> used; std::map<std::string, std::vector<int>> pages; // language -> picture per name
	std::map<std::string, Picture> cache; bool first = true;
	for (auto& L : languages)
	{
		cache.clear(); std::vector<int>& page = pages[L];
		for (auto& t : textures) { Bytes b; if (load("data\\" + L + "\\art\\textures\\" + t, b) || load("art\\textures\\" + t, b)) decodeTGA(b, cache[t]); }
		for (const char* n : NAMES)
		{
			auto i = all.find(lower(n)); int job = -1;
			if (i != all.end())
			{
				const Image& m = i->second; Picture& t = cache[m.texture];
				if (m.l >= 0 && m.t >= 0 && m.r - m.l >= 16 && m.b - m.t >= 16 && m.r <= t.w && m.b <= t.h && !t.p.empty())
				{
					Job j; j.in.w = m.r - m.l; j.in.h = m.b - m.t; j.in.p.resize((size_t)j.in.w * j.in.h * 3);
					for (int c = 0; c < 3; ++c) for (int y = 0; y < j.in.h; ++y) memcpy(j.in.at(c, y), t.at(c, m.t + y) + m.l, j.in.w * sizeof(float));
					const std::string key = std::to_string(j.in.w) + ":" + std::string((const char*)j.in.p.data(), j.in.p.size() * sizeof(float));
					auto k = known.find(key);
					if (k != known.end()) job = k->second; else { known[key] = job = (int)jobs.size(); jobs.push_back(std::move(j)); }
				}
			}
			page.push_back(job);
		}
	}
	const int CW = 240, CH = 192, E = 2, W = 2048, COLS = W / (CW + 2 * E), ROWS = W / (CH + 2 * E); // E: repeated edge against bleeding
	std::vector<int> slot; int count = 0; // only names that every language has
	for (size_t i = 0; i < _countof(NAMES); ++i) { bool ok = true; for (auto& p : pages) ok = ok && p.second[i] >= 0; slot.push_back(ok ? count++ : -1); }
	if (count == 0) return 4;

	std::atomic<int> next(0), done(0); std::vector<std::thread> pool;
	const int threads = std::max(1, std::min(16, (int)std::thread::hardware_concurrency() - 1));
	for (int i = 0; i < threads; ++i) pool.emplace_back([&] { for (int j; (j = next++) < (int)jobs.size(); ++done) { Picture big = enlarge(jobs[j].in); jobs[j].out = resize(big, CW, CH); } });
	while (done < (int)jobs.size()) { printf("%d\n", done * 100 / (int)jobs.size()); fflush(stdout); Sleep(200); }
	for (auto& t : pool) t.join();

	struct Out { std::string name; std::string data; int same; }; std::vector<Out> files; const int per = COLS * ROWS;
	std::string ini = "; Zero Hour LAN: enlarged on this computer from the installed game\r\n";
	auto height = [&](int p) { int rows = (std::min(per, count - p * per) + COLS - 1) / COLS, h = 256; while (h < rows * (CH + 2 * E)) h *= 2; return h; };
	for (size_t i = 0; i < slot.size(); ++i) if (slot[i] >= 0)
	{
		char s[512]; const int p = slot[i] / per, k = slot[i] % per, x = k % COLS * (CW + 2 * E) + E, y = k / COLS * (CH + 2 * E) + E;
		sprintf_s(s, "\r\nMappedImage %s\r\n  Texture = ZHLanButtons%d.tga\r\n  TextureWidth = %d\r\n  TextureHeight = %d\r\n  Coords = Left:%d Top:%d Right:%d Bottom:%d\r\n  Status = NONE\r\nEnd\r\n", NAMES[i], p + 1, W, height(p), x, y, x + CW, y + CH); ini += s;
	}
	files.push_back({ "Data\\INI\\MappedImages\\HandCreated\\ZHLanButtons.ini", ini, -1 });
	for (auto& L : pages) for (int p = 0; p * per < count; ++p)
	{
		const int H = height(p); std::string t(18 + (size_t)W * H * 3, 0); t[2] = 2; t[12] = (char)(W & 255); t[13] = (char)(W >> 8); t[14] = (char)(H & 255); t[15] = (char)(H >> 8); t[16] = 24; t[17] = 0x20;
		for (size_t i = 0; i < slot.size(); ++i) if (slot[i] >= 0 && slot[i] / per == p)
		{
			Picture& a = jobs[L.second[i]].out; const int k = slot[i] % per, x0 = k % COLS * (CW + 2 * E), y0 = k / COLS * (CH + 2 * E);
			for (int y = 0; y < CH + 2 * E; ++y) for (int x = 0; x < CW + 2 * E; ++x) for (int c = 0; c < 3; ++c)
				t[18 + ((size_t)(y0 + y) * W + x0 + x) * 3 + 2 - c] = (char)(u8)(std::min(1.f, std::max(0.f, a.at(c, std::min(CH - 1, std::max(0, y - E)))[std::min(CW - 1, std::max(0, x - E))])) * 255 + .5f);
		}
		const std::string n = "ZHLanButtons" + std::to_string(p + 1) + ".tga"; int same = (int)files.size();
		if (!L.first.empty()) files.push_back({ "Data\\" + L.first + "\\Art\\Textures\\" + n, t, -1 }); else same = -1;
		if (first) files.push_back({ "Art\\Textures\\" + n, same < 0 ? t : "", same }); // for every other language; the same data
	 	if ((p + 1) * per >= count) first = false;
	}
	unsigned head = 16, at; for (auto& f : files) head += 9 + (unsigned)f.name.size();
	at = head; std::vector<unsigned> where; for (auto& f : files) { where.push_back(f.same < 0 ? at : where[f.same]); at += (unsigned)f.data.size(); }
	const std::wstring to = dir + L"\\ZHLan\\Pictures.zhlan", tmp = to + L".neu";
	FILE* o = _wfopen(tmp.c_str(), L"wb"); if (!o) return 5;
	auto put = [&](unsigned v) { const u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v }; fwrite(b, 1, 4, o); };
	fwrite("BIGF", 1, 4, o); fwrite(&at, 1, 4, o); put((unsigned)files.size()); put(head);
	for (size_t i = 0; i < files.size(); ++i) { put(where[i]); put((unsigned)files[files[i].same < 0 ? i : files[i].same].data.size()); fwrite(files[i].name.c_str(), 1, files[i].name.size() + 1, o); }
	for (auto& f : files) fwrite(f.data.data(), 1, f.data.size(), o);
	const bool bad = ferror(o) != 0;
	if (fclose(o) != 0 || bad) { DeleteFileW(tmp.c_str()); return 5; }
	if (!MoveFileExW(tmp.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(tmp.c_str()); return 5; }
	printf("100\n%d names, %d pictures, %d languages, %d threads\n", count, (int)jobs.size(), (int)pages.size(), threads);
	return 0;
}
