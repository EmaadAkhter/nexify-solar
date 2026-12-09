#!/usr/bin/env python3
"""Turn the Fusion 360 assembly (SolarRobot_assembly.f3d) into the web model.

Fusion keeps a tessellated copy of the design for its own viewport inside the
.f3d (a zip, zstd-compressed): OGS.BlobFolder/OGS/DefaultScene/world is the
scene graph and stream_mesh_000 holds the raw vertex and index buffers. This
script reads those two files, so it needs no Fusion licence or export step.

  pip install numpy zstandard
  python3 -I scripts/fusion/f3d_to_glb.py path/to/SolarRobot_assembly.f3d public/media/robot.glb.gz facts.json

It welds and quantizes the meshes (KHR_mesh_quantization) and gzips the GLB.
facts.json holds the measurements model.tsx uses (glass position, carriage
travel); copy them over if the design changes.

What is kept: the panel, frame and legs, rails, the brush carriage, the
reference cell plate and the dock. Dropped: the floor slab, the wall and its
control box, and the callout plates (they are presentation props in the CAD).
Units: Fusion works in cm, Z up. The output is metres, Y up, centred on the
rig with the floor at y = 0.
"""
import bisect, io, json, re, struct, sys, zipfile
from collections import defaultdict

import numpy as np
import zstandard

SRC, OUT_GLB, OUT_JSON = sys.argv[1], sys.argv[2], sys.argv[3]

# ---------------------------------------------------------------- read archive
def read_member(z, name):
    info = z.getinfo(name)
    z.fp.seek(info.header_offset)
    head = z.fp.read(30)
    n, e = struct.unpack("<HH", head[26:30])
    z.fp.seek(info.header_offset + 30 + n + e)
    data = z.fp.read(info.compress_size)
    if info.compress_type == 93:  # zstd
        data = zstandard.ZstdDecompressor().decompress(data, max_output_size=info.file_size)
    return data

z = zipfile.ZipFile(SRC)
names = {i.filename.rsplit("/", 1)[-1]: i.filename for i in z.infolist() if "DefaultScene/" in i.filename}
W = read_member(z, names["world"])
S = read_member(z, names["stream_mesh_000"])

# ---------------------------------------------------------------- scene graph
u16 = lambda s: s.encode("utf-16le")
toks = []  # (offset, text) for every length-prefixed UTF-16 string
for m in re.finditer(rb"(?:[\x20-\x7e]\x00){3,}", W):
    toks.append((m.start(), m.group().decode("utf-16le")))
pos_of = lambda name: [s for s, t in toks if t == name]
instances = pos_of("Instance")  # one per component occurrence, in file order
bodies = pos_of("Body")
guid = re.compile(r"^[0-9A-F]{8}-[0-9A-F]{4}-")
appear = [(s, toks[k + 1][1]) for k, (s, t) in enumerate(toks)
          if t == "FPrioritizedProteinAttribute" and k + 1 < len(toks) and guid.match(toks[k + 1][1])]
appear_pos = [s for s, _ in appear]
face_tok = [s for s, t in toks if t == "Face"]
other_tok = sorted(s for s, t in toks if t in ("Edge", "SketchCurve", "ProfileFace", "ProfileEdge", "WorkPlane",
                                                "OriginPlane", "OriginAxis", "BillBoardAttribute", "Sketch3D", "Body"))

KEY, IB = u16("OgsSimpleMesh"), u16("AIndexBuffer")
recs = [m.start() for m in re.finditer(re.escape(KEY), W)]
faces = []
for n, i in enumerate(recs):
    # Only triangle meshes that belong to a B-rep face.
    jf = bisect.bisect_left(face_tok, i) - 1
    jo = bisect.bisect_left(other_tok, i) - 1
    if jf < 0 or (jo >= 0 and other_tok[jo] > face_tok[jf]):
        continue
    p = i + len(KEY)
    prim = struct.unpack("<I", W[p + 24:p + 28])[0]
    if prim != 4:
        continue
    end = recs[n + 1] if n + 1 < len(recs) else len(W)
    win = W[p + 28:min(end, p + 4028)]
    vb = None
    for m in re.finditer(re.escape(b"\x01" + b"\x00" * 7), win):
        k = m.start() + 8
        off, size = struct.unpack("<II", win[k:k + 8])
        if size and off + size <= len(S) and size % 4 == 0:
            vb = (off, size, k)
            break
    if not vb:
        continue
    off, size, k = vb
    rest = win[k + 8:k + 208]
    q = rest.find(IB)
    if q < 0:
        continue
    r = rest.find(struct.pack("<I", off + size), q)
    isize = struct.unpack("<I", rest[r + 4:r + 8])[0]
    idx = np.frombuffer(S, dtype="<u4", count=isize // 4, offset=off + size).astype(np.int64)
    nv = int(idx.max()) + 1
    stride = size // nv  # 56 bytes: position, normal, uv, tangent, bitangent
    v = np.frombuffer(S[off:off + size], dtype="<f4").reshape(nv, stride // 4)
    faces.append(dict(
        pos=v[:, :3].astype(np.float64), nrm=v[:, 3:6].astype(np.float64), idx=idx.reshape(-1, 3),
        comp=bisect.bisect_left(instances, i), body=bisect.bisect_left(bodies, i) - 1,
        ap=appear[bisect.bisect_left(appear_pos, i) - 1][1][:8],
    ))

# ---------------------------------------------------------------- classify
# Component numbers follow the order of occurrences in the design.
PANEL, RAILS, RAIL_CLAMPS, BRUSH_SHAFT, DRIVE, BRUSH, CARRIAGE_GEAR, CARRIAGE_COVER = 0, 1, 2, 3, 4, 5, 6, 7
DOCK, REF_PLATE, DOCK_INSIDE, BASE, WALL_BOX, WALL, CALLOUTS = 9, 10, 12, 14, 15, 16, 17

def bbox(fs):
    p = np.concatenate([f["pos"] for f in fs])
    return p.min(0), p.max(0)

by_body = defaultdict(list)
for f in faces:
    by_body[f["body"]].append(f)

def body_box(b):
    return bbox(by_body[b])

def group_of(f):
    c = f["comp"]
    if c in (WALL, WALL_BOX, CALLOUTS):
        return None
    if c == BASE:
        lo, hi = body_box(f["body"])
        return None if hi[2] <= 0.5 else "frame"  # the floor slab sits below z = 0
    if c == PANEL:
        return "panel"
    if c in (RAILS, RAIL_CLAMPS):
        return "frame"
    if c == CARRIAGE_COVER:
        return "carriage_cover"
    if c in (BRUSH_SHAFT, DRIVE, CARRIAGE_GEAR):
        return "carriage_drive"
    if c == BRUSH:
        return "brush"
    if c == REF_PLATE:
        lo, hi = body_box(f["body"])
        if f["ap"] == "329375D1" and hi[2] - lo[2] < 6:
            return "cell_twin" if lo[1] < 10 else ("cell_clean" if lo[1] < 25 else "refplate")
        return "refplate"
    if c == DOCK:
        lo, hi = body_box(f["body"])
        return "dock_cover" if hi[2] > 55 else "dock_base"
    if c == DOCK_INSIDE:
        return "dock_base"
    return None

MATERIALS = {
    # name: (rgb hex, metalness, roughness)
    "housing": ("#e9e5dc", 0.0, 0.55),
    "aluminium": ("#c3c8d0", 0.75, 0.35),
    "anodised": ("#8e959f", 0.6, 0.42),
    "cell": ("#1c3478", 0.25, 0.18),
    "cell_twin": ("#1c3478", 0.25, 0.18),
    "cell_clean": ("#1c3478", 0.25, 0.18),
    "dark": ("#2b2d32", 0.1, 0.6),
    "rubber": ("#18191c", 0.0, 0.85),
    "steel": ("#a8acb2", 0.9, 0.3),
    "brush": ("#f2a900", 0.0, 0.9),
}
AP_MAT = {"329375D1": "cell", "B624999B": "aluminium", "2F82D968": "anodised", "58170B42": "housing",
          "1C138342": "dark", "38AA81C9": "rubber", "DC7F241F": "steel", "3B2EFFE7": "dark",
          "981464EF": "dark", "4B3F2B59": "dark"}

def material_of(f, g):
    m = AP_MAT.get(f["ap"], "dark")
    if g in ("cell_twin", "cell_clean"):
        return g
    if g == "brush" and m == "housing":
        return "brush"  # the bristle discs
    if g in ("carriage_cover", "dock_cover") and m == "aluminium":
        return "housing"
    if g == "carriage_drive" and m == "housing":
        return "dark"  # motor bodies and gear covers
    return m

# ---------------------------------------------------------------- transform
def to_web(p):  # cm Z-up -> m Y-up
    return np.stack([p[..., 0], p[..., 2], -p[..., 1]], -1) * 0.01

kept = [(f, group_of(f)) for f in faces]
kept = [(f, g) for f, g in kept if g]
# The brush is 71 bristle discs of ~400 triangles each. Every other disc reads
# the same at web size and halves the brush.
discs = sorted({f["body"] for f, g in kept if g == "brush" and AP_MAT.get(f["ap"]) == "housing"})
drop = set(discs[1::2])
kept = [(f, g) for f, g in kept if not (g == "brush" and f["body"] in drop)]
allp = to_web(np.concatenate([f["pos"] for f, _ in kept]))
lo, hi = allp.min(0), allp.max(0)
origin = np.array([(lo[0] + hi[0]) / 2, 0.0, (lo[2] + hi[2]) / 2])  # floor (Fusion z = 0) stays at y = 0

def web(p):
    return to_web(p) - origin

# Node origins: the carriage moves along X; the brush spins about its own axis.
car = [f for f, g in kept if g in ("carriage_cover", "carriage_drive", "brush")]
clo, chi = bbox([f for f, g in kept if g == "carriage_cover"])
car_c = web((clo + chi) / 2)
br = [f for f, g in kept if g == "brush"]
bp = web(np.concatenate([f["pos"] for f in br]))
# Brush axis: principal direction of the bristle-disc stack.
bc = bp.mean(0)
_, _, vt = np.linalg.svd(bp - bc, full_matrices=False)
axis = vt[0] if vt[0][2] < 0 else -vt[0]
# Rotation taking +Y to the axis.
yv = np.array([0, 1.0, 0])
cr = np.cross(yv, axis); s = np.linalg.norm(cr); cth = yv @ axis
K = np.array([[0, -cr[2], cr[1]], [cr[2], 0, -cr[0]], [-cr[1], cr[0], 0]])
R = np.eye(3) + K + K @ K * ((1 - cth) / (s * s))
q_w = np.sqrt(max(0, 1 + R[0, 0] + R[1, 1] + R[2, 2])) / 2
quat = [(R[2, 1] - R[1, 2]) / (4 * q_w), (R[0, 2] - R[2, 0]) / (4 * q_w), (R[1, 0] - R[0, 1]) / (4 * q_w), q_w]

def local(g, p, n):
    w, wn = web(p), to_web(n) / 0.01
    if g in ("carriage_cover", "carriage_drive"):
        return w - car_c, wn
    if g == "brush":
        return (w - bc) @ R, wn @ R  # inverse rotation (R orthonormal): world -> brush local
    return w, wn

# ---------------------------------------------------------------- build glTF
prims = defaultdict(lambda: ([], [], [], 0))
buckets = defaultdict(list)
for f, g in kept:
    buckets[(g, material_of(f, g))].append(f)

bin_ = io.BytesIO()
accessors, views, meshes = [], [], {}
def add_view(arr, target):
    while bin_.tell() % 4:
        bin_.write(b"\0")
    o = bin_.tell(); bin_.write(arr.tobytes())
    views.append({"buffer": 0, "byteOffset": o, "byteLength": arr.nbytes, "target": target})
    return len(views) - 1
def add_acc(arr, kind, comp, target, minmax=False):
    v = add_view(arr, target)
    a = {"bufferView": v, "componentType": comp, "count": len(arr), "type": kind}
    if minmax:
        a["min"] = arr.min(0).tolist(); a["max"] = arr.max(0).tolist()
    accessors.append(a)
    return len(accessors) - 1

mat_names = list(MATERIALS)
gl_mats = []
for name in mat_names:
    hexc, met, rough = MATERIALS[name]
    rgb = [int(hexc[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    lin = [(c / 12.92) if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in rgb]
    gl_mats.append({"name": name, "pbrMetallicRoughness": {"baseColorFactor": lin + [1], "metallicFactor": met, "roughnessFactor": rough}})

group_prims = defaultdict(list)
group_box = {}
tri_count = 0
built = []
for (g, m), fs in sorted(buckets.items()):
    P, N, I, base = [], [], [], 0
    for f in fs:
        p, n = local(g, f["pos"], f["nrm"])
        P.append(p); N.append(n); I.append(f["idx"] + base); base += len(p)
    P = np.concatenate(P); N = np.concatenate(N)
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
    I = np.concatenate(I).ravel()
    # Weld: CAD faces repeat shared vertices; merge equal position + normal.
    key = np.concatenate([np.round(P * 1e4), np.round(N * 100)], 1)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    P, N, I = P[first], N[first], inv.ravel()[I]
    tri = I.reshape(-1, 3)
    tri = tri[(tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])]
    I = tri.ravel()
    tri_count += len(tri)
    built.append((g, m, P, N, I))
    lo_, hi_ = group_box.get(g, (P.min(0), P.max(0)))
    group_box[g] = (np.minimum(lo_, P.min(0)), np.maximum(hi_, P.max(0)))

# KHR_mesh_quantization: positions as int16 (dequantised by the mesh node's
# scale and offset), normals as int8, indices as uint16 where they fit.
def add_strided(arr, comp, kind, stride, normalized, minmax):
    rows = np.zeros((len(arr), stride), dtype=np.uint8)
    raw = arr.view(np.uint8).reshape(len(arr), -1)
    rows[:, :raw.shape[1]] = raw
    v = add_view(rows, 34962); views[v]["byteStride"] = stride
    a = {"bufferView": v, "componentType": comp, "count": len(arr), "type": kind}
    if normalized: a["normalized"] = True
    if minmax: a["min"] = arr.min(0).tolist(); a["max"] = arr.max(0).tolist()
    accessors.append(a); return len(accessors) - 1

dequant = {}
for g, (lo_, hi_) in group_box.items():
    scale = np.maximum(hi_ - lo_, 1e-6) / 65535.0
    dequant[g] = (lo_ + 32768 * scale, scale)
for g, m, P, N, I in built:
    off_, sc_ = dequant[g]
    q = np.clip(np.round((P - off_) / sc_), -32768, 32767).astype("<i2")
    nq = np.clip(np.round(N * 127), -127, 127).astype("<i1")
    idx = I.astype("<u2" if len(P) < 65536 else "<u4")
    group_prims[g].append({"attributes": {"POSITION": add_strided(q, 5122, "VEC3", 8, False, True),
                                          "NORMAL": add_strided(nq, 5120, "VEC3", 4, True, False)},
                           "indices": add_acc(idx, "SCALAR", 5123 if idx.dtype.itemsize == 2 else 5125, 34963),
                           "material": mat_names.index(m)})

nodes, gl_meshes = [], []
def mesh_node(g, **kw):
    gl_meshes.append({"name": g, "primitives": group_prims[g]})
    off_, sc_ = dequant[g]
    nodes.append({"name": g + "_mesh", "mesh": len(gl_meshes) - 1, "translation": off_.tolist(), "scale": sc_.tolist()})
    nodes.append({"name": g, "children": [len(nodes) - 1], **kw})
    return len(nodes) - 1

children = []
for g in ("panel", "frame", "refplate", "cell_twin", "cell_clean", "dock_base", "dock_cover"):
    children.append(mesh_node(g))
cover = mesh_node("carriage_cover"); drive = mesh_node("carriage_drive")
brush = mesh_node("brush", translation=(bc - car_c).tolist(), rotation=quat)
nodes.append({"name": "carriage", "translation": car_c.tolist(), "children": [cover, drive, brush]})
children.append(len(nodes) - 1)
nodes.append({"name": "robot", "children": children})
root = len(nodes) - 1

blob = bin_.getvalue()
while len(blob) % 4:
    blob += b"\0"
gltf = {"asset": {"version": "2.0", "generator": "nexify f3d_to_glb.py (from SolarRobot_assembly.f3d)"},
        "scene": 0, "scenes": [{"nodes": [root]}], "nodes": nodes, "meshes": gl_meshes, "materials": gl_mats,
        "accessors": accessors, "bufferViews": views,
        "extensionsUsed": ["KHR_mesh_quantization"], "extensionsRequired": ["KHR_mesh_quantization"], "buffers": [{"byteLength": len(blob)}]}
js = json.dumps(gltf, separators=(",", ":")).encode()
while len(js) % 4:
    js += b" "
import gzip
out = io.BytesIO()
with out as fh:
    fh.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(blob)))
    fh.write(struct.pack("<I4s", len(js), b"JSON")); fh.write(js)
    fh.write(struct.pack("<I4s", len(blob), b"BIN\0")); fh.write(blob)
    glb = fh.getvalue()
# Served gzipped and unpacked in the browser with DecompressionStream, so the
# size on the wire does not depend on the host compressing .glb files.
with open(OUT_GLB, "wb") as fh:
    fh.write(gzip.compress(glb, 9, mtime=0))
print("glb", len(glb), "gz", len(gzip.compress(glb, 9, mtime=0)))

# Facts the scenes need: where the glass is (for dust), how far the carriage runs.
gl = [f for f, g in kept if g == "panel" and f["ap"] == "329375D1"]
gp = web(np.concatenate([f["pos"] for f in gl]))
top = gp[gp[:, 1] > np.percentile(gp[:, 1], 0)]
rail = web(np.concatenate([f["pos"] for f, g in kept if g == "frame" and f["comp"] == RAILS]))
dlo, dhi = bbox([f for f, g in kept if g == "dock_cover"])
dock_c = web((dlo + dhi) / 2)
facts = {
    "bounds": {"min": (lo - origin).round(4).tolist(), "max": (hi - origin).round(4).tolist()},
    "glass": {"min": gp.min(0).round(4).tolist(), "max": gp.max(0).round(4).tolist()},
    "carriage": {"x": round(float(car_c[0]), 4), "halfWidth": round(float((chi[0] - clo[0]) / 200), 4),
                 "park": round(float(dock_c[0]), 4), "railMin": round(float(rail[:, 0].min()), 4)},
    "brushAxis": axis.round(4).tolist(),
    "triangles": tri_count,
}
json.dump(facts, open(OUT_JSON, "w"), indent=1)
print(json.dumps(facts))
