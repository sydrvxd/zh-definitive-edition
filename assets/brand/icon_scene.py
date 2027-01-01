"""Emblem of the game as a badge of forged metal: a sword behind a shield, wings of blades, an eagle and a star. Runs in Blender, every shape comes from own coordinates.
blender -b -P icon_scene.py -- <out.png> <size> <full|small> [samples]"""
import bpy, sys, math
import numpy as np
from mathutils import Matrix, Vector
from mathutils.geometry import delaunay_2d_cdt
OUT, SIZE, KIND = sys.argv[sys.argv.index('--') + 1:][:3]; SIZE = int(SIZE); SMALL = KIND == 'small'  # small: fewer, larger and brighter parts for 64 pixels and less
rest = sys.argv[sys.argv.index('--') + 4:]; SAMPLES = int(rest[0]) if rest else 128
bpy.ops.wm.read_factory_settings(use_empty=True); S = bpy.context.scene

# ---------------------------------------------------------------- materials
def material(name, base, rough, dirt=(.01, .013, .02), edge=None, reach=.35, grain=0.0, metal=1.0, wear=.75):
    m = bpy.data.materials.new(name); m.use_nodes = True; t = m.node_tree; N = t.nodes; L = t.links.new
    p = next(n for n in N if n.type == 'BSDF_PRINCIPLED'); p.inputs['Metallic'].default_value = metal
    ao = N.new('ShaderNodeAmbientOcclusion'); ao.inputs['Distance'].default_value = reach; ao.samples = 12
    r = N.new('ShaderNodeValToRGB'); r.color_ramp.elements[0].position = .25; r.color_ramp.elements[1].position = .85
    r.color_ramp.elements[0].color = (*dirt, 1); r.color_ramp.elements[1].color = (*base, 1); L(ao.outputs['AO'], r.inputs[0])
    # worn edges: where a rounded normal differs from the real one the metal is bare
    b = N.new('ShaderNodeBevel'); b.samples = 6; b.inputs['Radius'].default_value = .035
    g = N.new('ShaderNodeNewGeometry'); d = N.new('ShaderNodeVectorMath'); d.operation = 'DOT_PRODUCT'; L(b.outputs[0], d.inputs[0]); L(g.outputs['Normal'], d.inputs[1])
    w = N.new('ShaderNodeMapRange'); w.inputs['From Min'].default_value = .985; w.inputs['From Max'].default_value = .86; w.inputs['To Min'].default_value = 0; w.inputs['To Max'].default_value = wear; L(d.outputs['Value'], w.inputs[0])
    x = N.new('ShaderNodeMix'); x.data_type = 'RGBA'; col = [i for i in x.inputs if i.type == 'RGBA']; L(w.outputs[0], x.inputs[0]); L(r.outputs[0], col[0]); col[1].default_value = (*(edge or base), 1)
    L(next(o for o in x.outputs if o.type == 'RGBA'), p.inputs['Base Color'])
    n = N.new('ShaderNodeTexNoise'); n.inputs['Scale'].default_value = 3.1; n.inputs['Detail'].default_value = 8
    q = N.new('ShaderNodeMapRange'); q.inputs['From Min'].default_value = .3; q.inputs['From Max'].default_value = .7; q.inputs['To Min'].default_value = rough * .94; q.inputs['To Max'].default_value = rough * 1.06
    c = N.new('ShaderNodeTexCoord'); L(c.outputs['Object'], n.inputs['Vector']); L(n.outputs[0], q.inputs[0]); L(q.outputs[0], p.inputs['Roughness'])
    if grain:
        n2 = N.new('ShaderNodeTexNoise'); n2.inputs['Scale'].default_value = 26; n2.inputs['Detail'].default_value = 5; L(c.outputs['Object'], n2.inputs['Vector'])
        bu = N.new('ShaderNodeBump'); bu.inputs['Strength'].default_value = grain; bu.inputs['Distance'].default_value = .02; L(n2.outputs[0], bu.inputs['Height']); L(bu.outputs[0], p.inputs['Normal'])
    return m
BRIGHT = material('bright steel', (.74, .77, .81), .27, dirt=(.05, .065, .09), edge=(.95, .97, 1), grain=.035)
GOLD = material('old gold', (1.0, .60, .16), .24, dirt=(.16, .055, .008), edge=(1, .86, .50), grain=.035)
DARK = material('black steel', (.022, .050, .125), .36, dirt=(.003, .004, .008), edge=(.30, .42, .62), grain=.2, wear=.5)
STEEL = material('wing steel', (.56, .61, .68), .24, dirt=(.012, .017, .028), edge=(.97, .98, 1), grain=.03)
GUN = material('gun metal', (.150, .168, .205), .27, dirt=(.004, .005, .007), edge=(.62, .68, .78), grain=.04, wear=.9)
GRIP = material('leather', (.030, .022, .018), .55, metal=0, grain=.6, wear=0)
ENAMEL = material('enamel', (.014, .105, .44), .36, dirt=(.002, .010, .05), edge=(.05, .2, .6), wear=0)
next(n for n in ENAMEL.node_tree.nodes if n.type == 'BSDF_PRINCIPLED').inputs['Coat Weight'].default_value = .6
next(n for n in ENAMEL.node_tree.nodes if n.type == 'BSDF_PRINCIPLED').inputs['Coat Roughness'].default_value = .16
if SMALL:
    STEEL = material('wing steel', (.60, .66, .75), .38, dirt=(.02, .03, .05), edge=(1, 1, 1), reach=.22); BRIGHT = material('bright steel', (.84, .87, .92), .40, dirt=(.10, .12, .17), edge=(1, 1, 1), reach=.18)
    GOLD = material('old gold', (1.0, .62, .10), .40, dirt=(.25, .09, .005), edge=(1, .85, .40), reach=.18); GUN = material('gun metal', (.17, .20, .26), .38, dirt=(.004, .006, .012), edge=(.5, .58, .7))
    ENAMEL = material('enamel', (.015, .13, .60), .45, dirt=(.003, .02, .10), wear=0)
def glow(name, c, k):
    m = bpy.data.materials.new(name); m.use_nodes = True; p = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    p.inputs['Base Color'].default_value = (*c, 1); p.inputs['Emission Color'].default_value = (*c, 1); p.inputs['Emission Strength'].default_value = k; p.inputs['Roughness'].default_value = .08; return m
EYE = glow('eye', (1, .36, .01), .75)
PUPIL = glow('pupil', (.002, .002, .003), 0); GLINT = glow('glint', (1, 1, 1), 3)

# ---------------------------------------------------------------- shapes
def add(name, v, f, mat, smooth=40):
    me = bpy.data.meshes.new(name); me.from_pydata([tuple(map(float, a)) for a in v], [], [tuple(map(int, a)) for a in f]); me.materials.append(mat); me.validate(); me.update()
    o = bpy.data.objects.new(name, me); S.collection.objects.link(o)
    if smooth:
        me.shade_smooth()
        me.set_sharp_from_angle(angle=math.radians(smooth))
    return o
def spline(p, n=14, closed=True):
    """Curve through the points. A point with a third value is a sharp corner."""
    q = [np.array(a[:2], float) for a in p]; hard = [len(a) > 2 for a in p]; k = len(q); out = []
    for i in range(k if closed else k - 1):
        a, b = q[i], q[(i + 1) % k]; pa = q[i - 1] if (closed or i) else a; nb = q[(i + 2) % k] if (closed or i + 2 < k) else b
        ta = (b - a) if hard[i] else (b - pa) / 2; tb = (b - a) if hard[(i + 1) % k] else (nb - a) / 2
        for j in range(n):
            t = j / n; out.append((2*t**3 - 3*t*t + 1) * a + (t**3 - 2*t*t + t) * ta + (-2*t**3 + 3*t*t) * b + (t**3 - t*t) * tb)
    if not closed: out.append(q[-1])
    return np.array(out)
def edge_distance(P, line):
    A = line; B = np.roll(line, -1, 0); d = B - A; out = np.empty(len(P))
    for s in range(0, len(P), 4000):
        p = P[s:s + 4000, None]; t = np.clip(((p - A) * d).sum(-1) / np.maximum((d * d).sum(-1), 1e-12), 0, 1); out[s:s + 4000] = np.sqrt((((A + t[..., None] * d) - p) ** 2).sum(-1).min(1))
    return out
def plate(name, line, height, mat, step=.05, z=0.0, skirt=.35, smooth=40):
    """A body with exactly this outline; height(points, distance to the edge) gives its surface."""
    lo, hi = line.min(0), line.max(0); xs = np.arange(lo[0], hi[0], step); ys = np.arange(lo[1], hi[1], step * .866)
    g = np.array([(x + (step / 2 if j % 2 else 0), y) for j, y in enumerate(ys) for x in xs])
    A = line; B = np.roll(line, -1, 0); inside = np.zeros(len(g), bool)
    for a, b in zip(A, B):
        c = (a[1] > g[:, 1]) != (b[1] > g[:, 1]); inside ^= c & (g[:, 0] < (b[0] - a[0]) * (g[:, 1] - a[1]) / (b[1] - a[1] + 1e-15) + a[0])
    g = g[inside]; g = g[edge_distance(g, line) > step * .45]
    n = len(line); pts = np.vstack([line, g]); r = delaunay_2d_cdt([Vector(p) for p in pts], [(i, (i + 1) % n) for i in range(n)], [list(range(n))], 1, 1e-7)
    P = np.array([tuple(p) for p in r[0]]); F = [tuple(f) for f in r[2]]; d = edge_distance(P, line); h = height(P, d) + z
    V = [(x, y, k) for (x, y), k in zip(P, h)]; low = {}; faces = [f if ((P[f[1]] - P[f[0]])[0] * (P[f[2]] - P[f[0]])[1] - (P[f[1]] - P[f[0]])[1] * (P[f[2]] - P[f[0]])[0]) > 0 else f[::-1] for f in F]
    count = {}
    for f in faces:
        for i in range(3): count[(f[i], f[(i + 1) % 3])] = 1
    for (a, b) in list(count):
        if (b, a) not in count:
            for k in (a, b):
                if k not in low: low[k] = len(V); V.append((P[k][0], P[k][1], h[k] - skirt))
            faces.append((b, a, low[a], low[b]))
    return add(name, V, faces, mat, smooth)
def smoothstep(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)

def feather(name, root, tip, bend, width, z0, z1, mat, tilt=0.0, ridge=.10, notch=(), barbs=True, point=.62, thick=.05, split=.44, mirror=False):
    """A feather like a forged blade: ridge in the middle, two sloping sides, slanting point, cuts in the vane."""
    a, b = np.array(root, float), np.array(tip, float); d = b - a; L = np.hypot(*d); u = d / L; v = np.array([-u[1], u[0]]); c = (a + b) / 2 + v * bend * L
    nt, ns = max(40, int(L * (90 if barbs else 40))), 15; V = []; F = []
    for i in range(nt + 1):
        t = i / nt; p = (1-t)**2 * a + 2*t*(1-t) * c + t*t * b; g = 2*(1-t) * (c - a) + 2*t * (b - c); g /= np.hypot(*g); q = np.array([-g[1], g[0]])
        body = .55 + .45 * float(smoothstep(0, .35, np.array(t)))
        def side(s): # half width on this side
            e = point + (.10 if s > 0 else -.06); k = 1.0 if t < e else max(0.0, 1 - ((t - e) / (1 - e)) ** 1.75)
            w = width * body * (split if s > 0 else 1 - split) * k
            for (nt0, ns0, depth) in notch:
                if ns0 == (1 if s > 0 else -1): x = (t - nt0) / .045; w *= 1 - depth * max(0.0, 1 - abs(x)) if x < 0 else 1 - depth * max(0.0, 1 - x * .28)
            return w
        wl, wr = side(1), side(-1)
        for j in range(ns):
            s = 1 - 2 * j / (ns - 1); w = (wl if s > 0 else wr) * abs(s); o = math.copysign(w, s)
            z = z0 + (z1 - z0) * t + tilt * o + ridge * (1 - abs(s)) * min(1.0, (wl + wr) / width * 1.2)
            if abs(s) < .10: z += .030 * (1 - t * .8)
            if barbs and abs(s) > .12: z += .0065 * math.sin((t * L - abs(o) * .9) * 74) * min(1, abs(s) * 2) * (1 - abs(s) ** 3)
            V.append((*(p + q * o), z))
    for i in range(nt):
        for j in range(ns - 1): F.append((i*ns + j, i*ns + j + 1, (i+1)*ns + j + 1, (i+1)*ns + j))
    n = len(V); rim = [i * ns for i in range(nt + 1)] + [i * ns + ns - 1 for i in range(nt, -1, -1)]
    V += [(V[k][0], V[k][1], V[k][2] - thick) for k in rim]
    for i in range(len(rim)): k = (i + 1) % len(rim); F.append((rim[i], rim[k], n + k, n + i))
    if mirror: V = [(-x, y, z) for x, y, z in V]; F = [f[::-1] for f in F]
    o = add(name, V, F, mat, 28)
    return o
def curve(p, n=60):
    q = spline(p, 24, closed=False); s = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]; s /= s[-1]
    return lambda t: np.array([np.interp(t, s, q[:, 0]), np.interp(t, s, q[:, 1])])
def horn(name, pts, r, mat):
    """A round tapering body along points (x, y, z) with a radius for each: claws."""
    c = bpy.data.curves.new(name, 'CURVE'); c.dimensions = '3D'; c.bevel_depth = 1; c.bevel_resolution = 8; c.use_fill_caps = True; c.resolution_u = 16
    s = c.splines.new('NURBS'); s.points.add(len(pts) - 1); s.use_endpoint_u = True; s.order_u = 3
    for k, (p, w) in enumerate(zip(pts, r)): s.points[k].co = (*p, 1); s.points[k].radius = w
    c.materials.append(mat); o = bpy.data.objects.new(name, c); S.collection.objects.link(o); return o

def loft(name, rows, mat, smooth=25):
    """Surface over rows of points with the same count, closed at both ends of a row by a skirt."""
    n = len(rows[0]); V = [p for r in rows for p in [(r[0][0], r[0][1], r[0][2] - .4), *r, (r[-1][0], r[-1][1], r[-1][2] - .4)]]; n += 2
    return add(name, V, [(i*n + j, (i+1)*n + j, (i+1)*n + j + 1, i*n + j + 1) for i in range(len(rows) - 1) for j in range(n - 1)], mat, smooth)
def rim(name, line, profile, mat, smooth=35):
    """Moulding along a closed outline; profile holds (distance inwards, height)."""
    e = np.roll(line, -1, 0) - line; e /= np.linalg.norm(e, axis=1)[:, None]; nr = np.c_[-e[:, 1], e[:, 0]]
    if (np.roll(line, -1, 0)[:, 0] * line[:, 1] - line[:, 0] * np.roll(line, -1, 0)[:, 1]).sum() > 0: nr = -nr
    pn = np.roll(nr, 1, 0); m = nr + pn; m /= np.maximum((m * nr).sum(1), .35)[:, None]; k = len(line); V = [(*(p + q * o), z) for o, z in profile for p, q in zip(line, m)]
    F = [(j*k + i, j*k + (i+1) % k, (j+1)*k + (i+1) % k, (j+1)*k + i) for j in range(len(profile) - 1) for i in range(k)]
    if (np.roll(line, -1, 0)[:, 0] * line[:, 1] - line[:, 0] * np.roll(line, -1, 0)[:, 1]).sum() > 0: F = [f[::-1] for f in F]
    return add(name, V, F, mat, smooth)
# ---------------------------------------------------------------- blades: the parts of wings and tail
def along(p):
    """Points of an edge at any t from 0 to 1, and the t of its corners."""
    q = np.array([a[:2] for a in p], float); d = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]; d /= d[-1]
    return (lambda t: np.array([np.interp(t, d, q[:, 0]), np.interp(t, d, q[:, 1])])), list(d)
def smooth_edge(p): return [tuple(a) for a in spline(p, 10, closed=False)]
def vane(name, lead, trail, z0, z1, mat, cham=.075, ridge=.44, high=.17, line=True, mirror=False, thick=.30):
    """A blade between two edges that meet in the tip: bevelled rim, two sloping faces, an engraved line."""
    L, a = along(lead); R, b = along(trail); ts = sorted({round(t, 4) for t in [*np.linspace(0, 1, 50), *a, *b]}); W = max(np.hypot(*(R(t) - L(t))) for t in ts); rows = []
    for t in ts:
        p, q = L(t), R(t); w = np.hypot(*(q - p)); u = (q - p) / max(w, 1e-9); c = min(cham, w * .22); z = z0 + (z1 - z0) * t; f = min(1, w / W * 1.3); k = min(1, w / (cham * 5)); m = ridge * w
        x = [(0, 0), (c, .10 * k), (m, (.10 + high * f) * k), (w - c, .08 * k), (w, 0)]
        if line and not SMALL: # engraved line on the upper face
            g = c + (m - c) * .52; e = min(.022, w * .03); h = lambda v: (.10 + high * f * (v - c) / max(m - c, 1e-6)) * k; x[2:2] = [(g - e, h(g - e)), (g, h(g) - .045 * k), (g + e, h(g + e))]
        rows.append([(*(p + u * o), z + h) for o, h in x])
    n = len(rows[0]) + 2; V = [v for r in rows for v in [(r[0][0], r[0][1], r[0][2] - thick), *r, (r[-1][0], r[-1][1], r[-1][2] - thick)]]
    F = [(i*n + j, i*n + j + 1, (i+1)*n + j + 1, (i+1)*n + j) for i in range(len(rows) - 1) for j in range(n - 1)]
    if mirror: V = [(-x, y, z) for x, y, z in V]
    o = add(name, V, F, mat, 13); me = o.data
    if sum(p.normal.z * p.area for p in me.polygons) < 0: me.flip_normals()
    return o
def both(f):
    for m in (False, True): f(m)

# ---------------------------------------------------------------- sword, stands behind the shield with its point down
B = 1.25 if SMALL else 1.0; rows = []
for y, w, f in ((3.0, .52, 1), (-3.40, .50, 1), (-3.50, .50, 0), (-4.22, .48, 0), (-5.20, .001, 0)):
    w *= B; g = .15 * B * min(1, w / .3); on = w > .01; z = lambda v: v if on else .30
    rows.append([(-w, y, .30), (-w * .74, y, z(.44)), (-g, y, z(.54)), (-g * .7, y, z(.56 - .12 * f)), (0, y, z(.56 - .13 * f + .10 * (1 - f))), (g * .7, y, z(.56 - .12 * f)), (g, y, z(.54)), (w * .74, y, z(.44)), (w, y, .30)])
loft('sword', rows, BRIGHT, 10)
guard = [(0, 3.30), (.52, 3.34), (1.30, 3.22), (1.86, 2.78), (1.98, 2.42), (1.62, 2.70), (1.18, 2.86), (.62, 2.84), (.50, 2.62), (0, 2.50)]
if SMALL: guard = [(x * 1.12, 2.92 + (y - 2.92) * 1.35) for x, y in guard]
guard = np.array(guard + [(-x, y) for x, y in guard[-2:0:-1]])
def slab(name, line, z, mat, c=.10, up=.15, deep=.5, inlay=0):
    """A flat body with a bevelled edge, with an inlay also a sunk field."""
    p = [(0, z - deep), (0, z), (c, z + up)]
    if inlay: p += [(c + inlay, z + up), (c + inlay + .03, z + up - .06)]
    rim(name, line, p, mat, 13); e = np.roll(line, -1, 0) - line; e /= np.linalg.norm(e, axis=1)[:, None]; nr = np.c_[-e[:, 1], e[:, 0]]
    if (np.roll(line, -1, 0)[:, 0] * line[:, 1] - line[:, 0] * np.roll(line, -1, 0)[:, 1]).sum() > 0: nr = -nr
    m = nr + np.roll(nr, 1, 0); m /= np.maximum((m * nr).sum(1), .35)[:, None]; plate(name + ' top', line + m * p[-1][0], lambda P, d: 0 * d + p[-1][1], mat if not inlay else DARK, step=.2, skirt=.05)
slab('guard', guard, .62, GUN)
if not SMALL:
    horn('grip', [(0, 3.2, .62), (0, 3.7, .66), (0, 4.45, .62)], [.19, .215, .17], GRIP)
    for i in range(9): # wire around the grip
        y = 3.42 + i * .112; r = .222 - .03 * abs(i - 3) / 6
        bpy.ops.mesh.primitive_torus_add(major_radius=r, minor_radius=.024, location=(0, y, .65), rotation=(math.pi / 2 + .12, 0, 0), major_segments=40, minor_segments=8); bpy.context.object.data.materials.append(GOLD); bpy.context.object.data.shade_smooth()
else: horn('grip', [(0, 3.2, .62), (0, 3.7, .66), (0, 4.45, .62)], [.27, .29, .25], GUN)
pr = .50 if SMALL else .40; oct8 = np.array([(pr * math.sin(math.pi * (i + .5) / 4), 4.72 + pr * math.cos(math.pi * (i + .5) / 4)) for i in range(8)])
slab('pommel', oct8, .70, GUN, c=.12, inlay=0 if SMALL else .05)
if not SMALL:
    bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=.15, location=(0, 4.72, .74)); bpy.context.object.data.materials.append(GOLD); bpy.context.object.data.shade_smooth()

# ---------------------------------------------------------------- shield: blue enamel over engraved rays
half = [(0, 1.98, 1), (.95, 2.12), (1.85, 2.52), (2.62, 3.22, 1), (2.84, 2.30), (2.86, 1.00), (2.60, -.70), (1.72, -2.45), (0, -4.10, 1)]
shape = spline(half + [(-x, *r) for x, *r in half[-2:0:-1]], 14)
rim('rim', shape, [(0, .5), (0, .86), (.05, .96), (.13, .96), (.18, .86), (.20, .74)], STEEL, 13)
def rays(P, d): a = np.arctan2(P[:, 0], P[:, 1] + .35); return .70 + .05 * smoothstep(0, .5, d) + (0 if SMALL else .020) * np.abs(((a * 40 / (2 * math.pi)) % 1) * 2 - 1)
inner = shape * .985 * np.array([.95, .965]) + np.array([0, .0]); plate('field', inner, rays, ENAMEL, step=.032, skirt=.1, smooth=50)

# ---------------------------------------------------------------- wings: four blades on each side, three in small pictures, the upper ones lie on top
def wing(m):
    n = 3 if SMALL else 4; tip = curve([(5.06, 3.78), (4.42, 2.36), (3.72, 1.04)] if SMALL else [(5.06, 3.78), (4.50, 2.40), (3.88, 1.14), (3.20, .02)]); a0 = curve([(1.20, 1.92), (1.16, .95), (1.02, .0)] if SMALL else [(1.20, 1.92), (1.16, .95), (1.02, .0), (.92, -.55)])
    for i in range(n):
        u = i / (n - 1); t = tip(u); a = a0(u); b = a0(min(1, u + (.42 if SMALL else .38))) + np.array([.0, -.10 - (.35 if u == 1 else 0)]); d = t - a; d /= np.hypot(*d); q = np.array([d[1], -d[0]])
        w = (1.12 if SMALL else 1.02) * (1 - .10 * u); lead = smooth_edge([tuple(a), tuple((a + t) / 2 + q * .13), tuple(t)]) # the upper edge hangs a little
        corner = t - d * (1.18 - .25 * u) * (1.15 if SMALL else 1) + q * w * .80; trail = smooth_edge([tuple(b), tuple((b + corner) / 2 + q * .06), tuple(corner)]) + [tuple(t)]
        vane('blade', lead, trail, 1.62 - .13 * i * (5 / n), 1.74 - .13 * i * (5 / n), STEEL, cham=.10 if SMALL else .07, ridge=.46, high=.20, mirror=m)
both(wing)

# ---------------------------------------------------------------- golden inner wings, rise beside the head
def inner_wing(m):
    vane('gold', smooth_edge([(.55, -1.86), (1.50, -.95), (2.06, .30), (2.66, 2.24)]), smooth_edge([(.05, -1.30), (.76, -.45), (1.30, .50), (1.76, 1.36)]) + [(2.66, 2.24)], 1.72, 1.96, GOLD, cham=.09, ridge=.50, high=.20, mirror=m)
both(inner_wing)

# ---------------------------------------------------------------- tail
def tail(m):
    if not SMALL: vane('tail', smooth_edge([(.62, -1.35), (1.18, -2.3), (1.62, -3.30)]), smooth_edge([(.28, -1.45), (.66, -2.4), (.92, -3.02)]) + [(1.62, -3.30)], 1.46, 1.50, STEEL, ridge=.5, high=.13, line=False, mirror=m)
    k = 1.35 if SMALL else 1
    vane('tail', smooth_edge([(.46 * k, -1.25), (.84 * k, -2.5), (1.02 * k, -3.72)]), smooth_edge([(.0, -1.35), (.20 * k, -2.6), (.40 * k, -3.34)]) + [(1.02 * k, -3.72)], 1.58, 1.62, STEEL, ridge=.5, high=.14, line=False, mirror=m)
both(tail)
k = 1.3 if SMALL else 1
vane('tail', [(-.36 * k, -1.2), (-.44 * k, -3.30), (0, -4.12)], [(.36 * k, -1.2), (.44 * k, -3.30), (0, -4.12)], 1.74, 1.76, STEEL, ridge=.5, high=.20, line=False)

# ---------------------------------------------------------------- star
sy = -.62
def star(name, R, z0, z1, mat, inner=.40):
    r = R * inner; V = [(0, sy, z1)] + [((R if i % 2 == 0 else r) * math.sin(math.pi * i / 5), sy + (R if i % 2 == 0 else r) * math.cos(math.pi * i / 5), z0) for i in range(10)]; V += [(x, y, z0 - .35) for x, y, _ in V[1:]]
    add(name, V, [(0, (i + 1) % 10 + 1, i + 1) for i in range(10)] + [(i + 1, (i + 1) % 10 + 1, (i + 1) % 10 + 11, i + 11) for i in range(10)], mat, 0)
R = 1.55 if SMALL else 1.40
star('star back', R * (1.26 if SMALL else 1.17), 2.32, 2.32, GUN, .44); star('star', R, 2.52, 2.86, BRIGHT)

# ---------------------------------------------------------------- head, looks to the right: flat crown, heavy brow, long hooked beak
before = set(bpy.data.objects)
skull = spline([(1.06, 3.88), (.72, 4.06), (.18, 4.17), (-.42, 4.10), (-.94, 3.80), (-1.24, 3.24), (-1.38, 2.5), (-1.46, 1.75), (-1.26, 1.05), (-.6, .70), (.3, .66), (1.0, 1.0), (1.18, 1.65), (1.04, 2.20), (.90, 2.60), (.98, 2.86), (1.16, 3.20), (1.18, 3.62)], 10)
def bump(P, x, y, rx, ry, a=0): c, s = math.cos(a), math.sin(a); X = P[:, 0] - x; Y = P[:, 1] - y; return np.exp(-(((X * c + Y * s) / rx) ** 2 + ((-X * s + Y * c) / ry) ** 2))
def top(P, d):
    h = 1.75 + .78 * np.sqrt(np.clip(1 - (1 - np.clip(d / .95, 0, 1)) ** 2, 0, 1))
    return h - .30 * bump(P, .74, 3.36, .34, .17, -.2) + .08 * bump(P, .25, 3.0, .42, .26, .3)
plate('head', skull, top, BRIGHT, step=.045, skirt=.5)
def surface(p): P = np.array([p], float); return float(top(P, edge_distance(P, skull))[0])
# brow: falls towards the beak, that makes the look stern
brow = spline([(1.34, 3.36, 1), (1.20, 3.60), (.78, 3.80), (.22, 3.92), (-.34, 3.86, 1), (.16, 3.72), (.66, 3.56)], 12)
plate('brow', brow, lambda P, d: 2.56 + .24 * np.sqrt(np.clip(d / .11, 0, 1)) - .10 * np.abs(P[:, 0] - .6), BRIGHT, step=.03, skirt=.5)
plate('lid', spline([(1.22, 3.36, 1), (.80, 3.62), (.22, 3.66, 1), (.44, 3.30), (.86, 3.16)], 10), lambda P, d: 2.30 + .02 * d, DARK, step=.04, skirt=.1)
bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=.185, location=(.80, 3.41, 2.27)); bpy.context.object.data.materials.append(EYE); bpy.context.object.data.shade_smooth()
bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=12, radius=.085, location=(.84, 3.42, 2.40)); bpy.context.object.data.materials.append(PUPIL); bpy.context.object.data.shade_smooth()
bpy.ops.mesh.primitive_uv_sphere_add(segments=16, ring_count=8, radius=.026, location=(.80, 3.47, 2.52)); bpy.context.object.data.materials.append(GLINT)
upper = spline([(1.02, 3.92, 1), (1.42, 4.02), (1.95, 3.90), (2.42, 3.54), (2.66, 3.00), (2.60, 2.34, 1), (2.38, 2.74), (2.04, 2.95), (1.56, 2.99), (1.10, 2.88), (.58, 2.86, 1), (1.02, 3.08), (1.22, 3.30), (1.24, 3.62)], 12)
def beak(P, d): return 1.95 + .60 * np.sqrt(np.clip(1 - (1 - np.clip(d / .50, 0, 1)) ** 2, 0, 1)) - .18 * bump(P, 1.56, 3.52, .12, .06, .5) + .09 * smoothstep(.05, -.05, P[:, 0] - 1.68 - .30 * (P[:, 1] - 3.4))
plate('beak', upper, beak, GOLD, step=.03, skirt=.5)
lower = spline([(.92, 2.84, 1), (1.50, 2.95), (2.02, 2.88, 1), (1.80, 2.62), (1.42, 2.48), (.98, 2.50)], 12)
plate('chin', lower, lambda P, d: 1.80 + .34 * np.sqrt(np.clip(d / .2, 0, 1)), GOLD, step=.035, skirt=.5)
# feathers lie in rows around the face and run back over the crown and down the neck; the rows furthest from the face come first
spine = curve([(.95, 3.42), (.30, 3.40), (-.16, 3.02), (-.30, 2.35), (-.20, 1.60), (-.10, 1.00)]); T = [0, .2, .42, .65, 1]
wide = lambda u: np.interp(u, T, [.66, .74, .94, 1.10, 1.16])
count = 4 if SMALL else 11
for k in range(count):
    u = .90 - (.90 - (.42 if SMALL else .09)) * k / (count - 1); c = spine(u); t = spine(min(1, u + .04)) - spine(u - .04); t /= np.hypot(*t); q = np.array([-t[1], t[0]]); n = (4 if SMALL else 6) - (u < .45); sz = float(np.interp(u, [.2, .9], [.46, 1.0])) * (1.4 if SMALL else 1)
    for i in sorted(range(n), key=lambda i: -abs(i - (n - 1) / 2)):
        s = ((i + (.5 if k % 2 else 0)) / (n - .5)) * 2 - 1; p = c + q * s * wide(u) * .92
        if p[0] > .25 and 2.55 < p[1] < 3.84 or p[0] > .62 and 2.3 < p[1] < 3.86 or p[0] > .95 and p[1] > 2.3: continue            # the face stays free
        if u < .4 and s > .55: continue
        a = math.atan2(t[1], t[0]) + s * (.50 if u > .4 else -.10 if s > 0 else .3); e = p + np.array([math.cos(a), math.sin(a)]) * sz * 1.18; zb = min(2.60, max(1.95, surface(p)))
        if e[1] > 4.02 or u < .4 and edge_distance(p[None], skull)[0] < .16: continue
        feather('neck', p, e, .07 * (1 if s > 0 else -1), sz * .92, zb - .14, zb + .12 - .20 * abs(s) - (.12 if k == 0 else 0), BRIGHT, ridge=.10 * sz + .02, point=.42, barbs=False, split=.5, thick=.06)
# the head is drawn large and then set above the star
k = .66 if SMALL else .69
for o in set(bpy.data.objects) - before: o.data.transform(o.matrix_world); o.matrix_world.identity(); o.data.transform(Matrix.Translation((-.17, -.34 if not SMALL else -.12, 1.10)) @ Matrix.Diagonal((k, k, k * .8, 1))); o.data.update()

# ---------------------------------------------------------------- light, camera
def area(loc, size, power, colour, aim=(0, 0, .8)):
    l = bpy.data.lights.new('l', 'AREA'); l.shape = 'RECTANGLE'; l.size, l.size_y = size; l.energy = power; l.color = colour; o = bpy.data.objects.new('l', l); S.collection.objects.link(o)
    o.location = loc; o.rotation_euler = (Vector(aim) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler(); return o
area((-7, 8, 9), (4.5, 4.5), 1900, (.95, .98, 1)); area((1, 11, 5), (12, 2.5), 900, (.86, .93, 1)); area((-11, -1, 4), (2, 10), 420, (.55, .75, 1))
area((11, 0, 1.2), (1.8, 9), 800, (1, .46, .14), (1, 0, .8)); area((3, -11, 4), (9, 2), 330, (1, .72, .46)); area((2, 2, 16), (5, 5), 420, (1, 1, 1)); area((-1, -9, 9), (12, 5), 900, (.80, .88, 1)); area((-5, -7, 13), (4, 6), 700, (.90, .95, 1))
w = bpy.data.worlds.new('w'); S.world = w; w.use_nodes = True; T = w.node_tree; bg = next(n for n in T.nodes if n.type == 'BACKGROUND'); bg.inputs[0].default_value = (.10, .15, .24, 1); bg.inputs[1].default_value = .55
cam = bpy.data.cameras.new('c'); cam.type = 'ORTHO'; cam.ortho_scale = 10.5; co = bpy.data.objects.new('c', cam); S.collection.objects.link(co); co.location = (0, -.03, 30); S.camera = co
S.render.engine = 'CYCLES'; S.cycles.samples = SAMPLES; S.cycles.use_denoising = True; S.render.film_transparent = True; S.render.resolution_x = S.render.resolution_y = SIZE
try:
    pr = bpy.context.preferences.addons['cycles'].preferences; pr.compute_device_type = 'OPTIX'; pr.get_devices()
    for d in pr.devices: d.use = d.type == 'OPTIX'
    S.cycles.device = 'GPU'
except Exception as e: print('no graphics card', e)
try: S.view_settings.view_transform = 'Khronos PBR Neutral'
except TypeError: S.view_settings.view_transform = 'Standard'
S.view_settings.exposure = -.20 if SMALL else -.08
S.render.image_settings.file_format = 'PNG'; S.render.image_settings.color_mode = 'RGBA'; S.render.filepath = OUT
bpy.ops.render.render(write_still=True)
