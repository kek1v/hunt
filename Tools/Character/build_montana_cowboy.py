"""Procedural Stocky Montana Cowboy Hunter generator for Blender 5.3+ & Unreal Engine 5.9.

Builds a sturdy, broad-shouldered male character rigged directly to the Epic Skeleton A-pose
armature (Source/SKMannequin_A_Pose/SK_Mannequin.fbx):
  - Stocky muscular build (broad sloped shoulders, thick chest, sturdy bare forearms & hands)
  - Weathered felt cowboy hat (cattleman crease crown, curved side-up brim, leather band & buckle)
  - Seamless sculpted male head/neck/upper-chest with eyelids, ears, natural hair, and sculpted beard
  - Crisp white ribbed cotton undershirt tucked into leather Western belt with oval rodeo buckle
  - Open Western plaid shirt with natural deltoid shoulder seam, collar, chest pockets, rolled sleeves
  - Tailored flared/bootcut indigo denim jeans (клеш) with cylindrical UVs & subtle denim twill
  - Chestnut-brown leather Western boots with solid stacked angled heels and detailed steel rowel spurs

Outputs:
  - Source/Blender/MontanaCowboy/SK_MontanaCowboy.blend
  - Source/Blender/MontanaCowboy/SK_MontanaCowboy.fbx
  - Source/Blender/MontanaCowboy/Textures/T_Cowboy_*_{D,R,N}.png
"""

from __future__ import annotations

import math
import os
from pathlib import Path

import bmesh
import bpy
from mathutils import Euler, Matrix, Vector
import numpy as np


REPO_ROOT = Path(__file__).resolve().parents[2]
REF_FBX_PATH = REPO_ROOT / "Source" / "SKMannequin_A_Pose" / "SK_Mannequin.fbx"
OUT_DIR = REPO_ROOT / "Source" / "Blender" / "MontanaCowboy"
TEX_DIR = OUT_DIR / "Textures"
PREVIEW_DIR = Path(
    os.environ.get(
        "HUNT_COWBOY_PREVIEW_DIR",
        r"C:\Users\dadda\.gemini\antigravity\brain\d532c18b-5fd3-4bae-bd03-eeb5846235f8\scratch\cowboy_previews",
    )
)


# ---------------------------------------------------------------------------
# Procedural Seamless 1K PBR Texture Generation (numpy -> PNG)
# ---------------------------------------------------------------------------

def _hash_noise_2d(h: int, w: int, scale: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    gh = max(2, h // scale)
    gw = max(2, w // scale)
    grid = rng.random((gh, gw), dtype=np.float32)
    y = np.linspace(0, gh, h, endpoint=False, dtype=np.float32)
    x = np.linspace(0, gw, w, endpoint=False, dtype=np.float32)
    y0 = np.floor(y).astype(np.int32) % gh
    x0 = np.floor(x).astype(np.int32) % gw
    y1 = (y0 + 1) % gh
    x1 = (x0 + 1) % gw
    fy = (y - np.floor(y))[:, None]
    fx = (x - np.floor(x))[None, :]
    fy = fy * fy * (3.0 - 2.0 * fy)
    fx = fx * fx * (3.0 - 2.0 * fx)
    c00 = grid[y0[:, None], x0[None, :]]
    c10 = grid[y0[:, None], x1[None, :]]
    c01 = grid[y1[:, None], x0[None, :]]
    c11 = grid[y1[:, None], x1[None, :]]
    return (c00 * (1 - fx) + c10 * fx) * (1 - fy) + (c01 * (1 - fx) + c11 * fx) * fy


def _fbm(h: int, w: int, scales: list[int], weights: list[float], seed: int) -> np.ndarray:
    out = np.zeros((h, w), dtype=np.float32)
    wsum = sum(weights)
    for i, (sc, wt) in enumerate(zip(scales, weights)):
        out += _hash_noise_2d(h, w, sc, seed + i * 97) * (wt / wsum)
    return out


def _height_to_normal(height: np.ndarray, strength: float = 2.0) -> np.ndarray:
    gx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5 * strength
    gy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 * strength
    nz = np.ones_like(height)
    nx = -gx
    ny = -gy
    inv_len = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz + 1e-8)
    n = np.stack([nx * inv_len * 0.5 + 0.5, ny * inv_len * 0.5 + 0.5, nz * inv_len * 0.5 + 0.5], axis=-1)
    return np.clip(n, 0.0, 1.0)


def _save_image_rgb(arr: np.ndarray, filepath: Path, colorspace: str = "sRGB") -> bpy.types.Image:
    h, w = arr.shape[:2]
    rgba = np.ones((h, w, 4), dtype=np.float32)
    if arr.ndim == 2:
        rgba[:, :, 0] = arr
        rgba[:, :, 1] = arr
        rgba[:, :, 2] = arr
    else:
        rgba[:, :, :3] = arr
    img = bpy.data.images.new(filepath.stem, width=w, height=h, alpha=False, float_buffer=False)
    img.colorspace_settings.name = colorspace
    img.pixels.foreach_set(rgba.ravel())
    img.filepath_raw = str(filepath)
    img.file_format = "PNG"
    img.save()
    return img


def generate_pbr_textures() -> dict[str, dict[str, bpy.types.Image]]:
    TEX_DIR.mkdir(parents=True, exist_ok=True)
    res = 1024
    yy, xx = np.mgrid[0:res, 0:res].astype(np.float32) / float(res)
    textures: dict[str, dict[str, bpy.types.Image]] = {}

    def make_set(name: str, base_rgb: np.ndarray, rough: np.ndarray, height: np.ndarray, norm_strength: float):
        normal_rgb = _height_to_normal(height, norm_strength)
        textures[name] = {
            "base": _save_image_rgb(np.clip(base_rgb, 0.0, 1.0), TEX_DIR / f"T_Cowboy_{name}_D.png", "sRGB"),
            "rough": _save_image_rgb(np.clip(rough, 0.05, 0.98), TEX_DIR / f"T_Cowboy_{name}_R.png", "Non-Color"),
            "normal": _save_image_rgb(normal_rgb, TEX_DIR / f"T_Cowboy_{name}_N.png", "Non-Color"),
        }

    # 1. Authentic Indigo Denim (crisp 3x1 diagonal twill + subtle vertical warp slubs, NO blotches)
    dn_soft = _fbm(res, res, [256, 64, 16], [0.45, 0.35, 0.20], 111)
    # Fine vertical warp slubs and tight diagonal denim twill
    slub_v = _hash_noise_2d(res, res, 4, 131) * 0.45 + np.sin(xx * res * 0.95 * math.pi) * 0.25 + 0.30
    twill = np.sin((xx * 2.0 + yy) * res * 0.95 * math.pi) * 0.5 + 0.5
    indigo_deep = np.array([0.050, 0.092, 0.175], dtype=np.float32)
    indigo_mid = np.array([0.078, 0.138, 0.242], dtype=np.float32)
    weft_white = np.array([0.22, 0.27, 0.35], dtype=np.float32)
    d_base = indigo_deep * (1.0 - dn_soft[..., None] * 0.35) + indigo_mid * (dn_soft[..., None] * 0.35)
    d_base = d_base * (0.88 + 0.18 * twill[..., None]) + weft_white * (0.075 * twill[..., None] * slub_v[..., None])
    d_rough = 0.88 - 0.05 * dn_soft + 0.04 * (1.0 - twill)
    d_height = twill * 0.70 + slub_v * 0.22 + dn_soft * 0.08
    make_set("Denim", d_base, d_rough, d_height, 3.6)

    # 2. Rugged Western Plaid Shirt (Warm Rust-Crimson, Espresso, Ochre & Cream Twill)
    tile = 4.0
    ux = (xx * tile) % 1.0
    vy = (yy * tile) % 1.0
    band_x = (ux < 0.48).astype(np.float32)
    band_y = (vy < 0.48).astype(np.float32)
    pin_x = ((ux > 0.22) & (ux < 0.26)).astype(np.float32)
    pin_y = ((vy > 0.22) & (vy < 0.26)).astype(np.float32)
    cream_x = ((ux > 0.72) & (ux < 0.755)).astype(np.float32)
    cream_y = ((vy > 0.72) & (vy < 0.755)).astype(np.float32)
    sh_twill = np.sin((xx + yy) * res * 0.75 * math.pi) * 0.5 + 0.5
    rust = np.array([0.44, 0.125, 0.068], dtype=np.float32)
    dark_rust = np.array([0.19, 0.072, 0.048], dtype=np.float32)
    espresso = np.array([0.062, 0.056, 0.054], dtype=np.float32)
    ochre = np.array([0.58, 0.42, 0.20], dtype=np.float32)
    cream = np.array([0.70, 0.64, 0.53], dtype=np.float32)
    pv = band_x + band_y
    s_base = np.where(pv[..., None] > 1.5, rust, np.where(pv[..., None] > 0.5, dark_rust, espresso))
    och_m = np.maximum(pin_x, pin_y)[..., None]
    crm_m = np.maximum(cream_x, cream_y)[..., None]
    s_base = s_base * (1.0 - 0.52 * och_m) + ochre * (0.52 * och_m)
    s_base = s_base * (1.0 - 0.46 * crm_m) + cream * (0.46 * crm_m)
    sn = _fbm(res, res, [128, 32, 8], [0.55, 0.30, 0.15], 222)
    s_base *= (0.89 + 0.18 * sh_twill[..., None]) * (0.94 + 0.10 * sn[..., None])
    make_set("WesternShirt", s_base, 0.86 + 0.06 * sn - 0.04 * sh_twill, sh_twill * 0.60 + sn * 0.40, 2.5)

    # 3. White Ribbed Cotton Undershirt (Майка)
    rib = np.sin(xx * 240.0 * math.pi) * 0.5 + 0.5
    wn = _fbm(res, res, [128, 32, 8], [0.55, 0.30, 0.15], 333)
    w_lo = np.array([0.77, 0.75, 0.71], dtype=np.float32)
    w_hi = np.array([0.92, 0.90, 0.87], dtype=np.float32)
    w_base = (w_lo * (1.0 - rib[..., None] * 0.45) + w_hi * (rib[..., None] * 0.45)) * (0.95 + 0.08 * wn[..., None])
    make_set("WhiteTank", w_base, 0.88 - 0.05 * rib, rib * 0.72 + wn * 0.28, 2.6)

    # 4. Rich Chestnut Brown Full-Grain Leather (Cowboy Boots)
    ln = _fbm(res, res, [128, 32, 12, 4], [0.42, 0.28, 0.18, 0.12], 444)
    grain = np.abs(_fbm(res, res, [48, 12], [0.6, 0.4], 451) - 0.5) * 2.0
    b_lo = np.array([0.135, 0.060, 0.025], dtype=np.float32)
    b_hi = np.array([0.33, 0.155, 0.068], dtype=np.float32)
    b_base = (b_lo * (1.0 - ln[..., None]) + b_hi * ln[..., None]) * (0.88 + 0.18 * grain[..., None])
    make_set("ChestnutLeather", b_base, 0.36 + 0.26 * (1.0 - ln), ln * 0.45 + grain * 0.55, 3.2)

    # 5. Dark Tooled Leather (Belt, Hatband, Spur Straps)
    dl_lo = np.array([0.068, 0.032, 0.015], dtype=np.float32)
    dl_hi = np.array([0.18, 0.092, 0.042], dtype=np.float32)
    dl_base = (dl_lo * (1.0 - ln[..., None]) + dl_hi * ln[..., None]) * (0.88 + 0.18 * grain[..., None])
    make_set("DarkLeather", dl_base, 0.44 + 0.22 * (1.0 - ln), ln * 0.5 + grain * 0.5, 3.2)

    # 6. Warm Weathered Saddle-Brown Wool Felt (Cowboy Hat)
    fn = _fbm(res, res, [128, 32, 8, 4], [0.45, 0.28, 0.17, 0.10], 555)
    f_lo = np.array([0.16, 0.105, 0.068], dtype=np.float32)
    f_hi = np.array([0.275, 0.192, 0.130], dtype=np.float32)
    f_base = f_lo * (1.0 - fn[..., None]) + f_hi * fn[..., None]
    make_set("HatFelt", f_base, 0.89 - 0.07 * fn, fn, 2.0)

    # 7. Clean Natural Tanned Male Skin (smooth undertone, micro-pores, NO blotchy spots)
    skn_macro = _fbm(res, res, [256, 64], [0.7, 0.3], 666)
    skn_pore = _fbm(res, res, [8, 4], [0.55, 0.45], 672)
    sk_lo = np.array([0.52, 0.345, 0.255], dtype=np.float32)
    sk_hi = np.array([0.60, 0.415, 0.315], dtype=np.float32)
    sk_base = sk_lo * (1.0 - skn_macro[..., None]) + sk_hi * skn_macro[..., None]
    sk_base *= (0.97 + 0.05 * skn_pore[..., None])
    make_set("Skin", sk_base, 0.50 + 0.08 * skn_pore, skn_pore * 0.7 + skn_macro * 0.3, 0.65)

    # 8. Rich Dark Chestnut-Brown Beard & Hair Strands (warm brown, not washed-out grey)
    strands = np.sin((xx * 210.0 + _fbm(res, res, [32, 8], [0.7, 0.3], 777) * 7.5) * math.pi) * 0.5 + 0.5
    hn = _fbm(res, res, [64, 16, 4], [0.4, 0.35, 0.25], 781)
    h_lo = np.array([0.055, 0.025, 0.010], dtype=np.float32)
    h_hi = np.array([0.175, 0.092, 0.042], dtype=np.float32)
    h_base = (h_lo * (1.0 - strands[..., None]) + h_hi * strands[..., None]) * (0.86 + 0.24 * hn[..., None])
    make_set("BeardHair", h_base, 0.78 + 0.14 * (1.0 - strands), strands * 0.78 + hn * 0.22, 4.8)

    return textures


def build_pbr_material(
    name: str,
    tex_set: dict[str, bpy.types.Image] | None = None,
    base_color: tuple[float, float, float, float] = (0.5, 0.5, 0.5, 1.0),
    metallic: float = 0.0,
    roughness: float = 0.7,
    uv_scale: float = 3.0,
    normal_strength: float = 0.85,
    subsurface: float = 0.0,
    sheen: float = 0.0,
    coat: float = 0.0,
) -> bpy.types.Material:
    mat = bpy.data.materials.new(name=name)
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    out.location = (500, 0)
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.location = (180, 0)
    bsdf.inputs["Base Color"].default_value = base_color
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    if subsurface > 0.0 and "Subsurface Weight" in bsdf.inputs:
        bsdf.inputs["Subsurface Weight"].default_value = subsurface
        if "Subsurface Scale" in bsdf.inputs:
            bsdf.inputs["Subsurface Scale"].default_value = 0.012
    if sheen > 0.0 and "Sheen Weight" in bsdf.inputs:
        bsdf.inputs["Sheen Weight"].default_value = sheen
        if "Sheen Roughness" in bsdf.inputs:
            bsdf.inputs["Sheen Roughness"].default_value = 0.65
    if coat > 0.0 and "Coat Weight" in bsdf.inputs:
        bsdf.inputs["Coat Weight"].default_value = coat
        if "Coat Roughness" in bsdf.inputs:
            bsdf.inputs["Coat Roughness"].default_value = 0.14

    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    if tex_set is not None:
        tc = nt.nodes.new("ShaderNodeTexCoord")
        tc.location = (-760, 0)
        mp = nt.nodes.new("ShaderNodeMapping")
        mp.location = (-560, 0)
        mp.inputs["Scale"].default_value = (uv_scale, uv_scale, uv_scale)
        nt.links.new(tc.outputs["UV"], mp.inputs["Vector"])

        t_base = nt.nodes.new("ShaderNodeTexImage")
        t_base.location = (-260, 240)
        t_base.image = tex_set["base"]
        nt.links.new(mp.outputs["Vector"], t_base.inputs["Vector"])
        nt.links.new(t_base.outputs["Color"], bsdf.inputs["Base Color"])

        t_rough = nt.nodes.new("ShaderNodeTexImage")
        t_rough.location = (-260, 0)
        t_rough.image = tex_set["rough"]
        nt.links.new(mp.outputs["Vector"], t_rough.inputs["Vector"])
        nt.links.new(t_rough.outputs["Color"], bsdf.inputs["Roughness"])

        t_norm = nt.nodes.new("ShaderNodeTexImage")
        t_norm.location = (-260, -260)
        t_norm.image = tex_set["normal"]
        nt.links.new(mp.outputs["Vector"], t_norm.inputs["Vector"])

        nmap = nt.nodes.new("ShaderNodeNormalMap")
        nmap.location = (0, -240)
        nmap.inputs["Strength"].default_value = normal_strength
        nt.links.new(t_norm.outputs["Color"], nmap.inputs["Color"])
        nt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])

    return mat


# ---------------------------------------------------------------------------
# Geometry & Seamless Cylindrical/Box UV Helpers
# ---------------------------------------------------------------------------

def finalize_mesh_object(
    name: str,
    bm: bmesh.types.BMesh,
    material: bpy.types.Material,
    subsurf_levels: int = 1,
    solidify_thickness: float = 0.0,
    solidify_offset: float = 1.0,
    auto_uv_scale: float = 1.0,
    uv_mode: str = "box",
) -> bpy.types.Object:
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()

    mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))
    mesh.update()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(material)

    if solidify_thickness > 0.0:
        sol = obj.modifiers.new("Solidify", "SOLIDIFY")
        sol.thickness = solidify_thickness
        sol.offset = solidify_offset
        sol.use_even_offset = True

    if subsurf_levels > 0:
        sub = obj.modifiers.new("Subsurf", "SUBSURF")
        sub.levels = subsurf_levels
        sub.render_levels = subsurf_levels

    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    for mod in list(obj.modifiers):
        bpy.ops.object.modifier_apply(modifier=mod.name)

    uv_layer = obj.data.uv_layers.active or obj.data.uv_layers.new(name="UVMap")
    mesh_data = obj.data
    verts = mesh_data.vertices
    for poly in mesh_data.polygons:
        if uv_mode == "cyl_z":
            # Seamless cylindrical wrap around Z (avoids triplanar vertical seam on legs, torso, hat)
            cx = sum(verts[mesh_data.loops[li].vertex_index].co.x for li in poly.loop_indices) / len(poly.loop_indices)
            cy = sum(verts[mesh_data.loops[li].vertex_index].co.y for li in poly.loop_indices) / len(poly.loop_indices)
            ref_a = math.atan2(cy, cx)
            for li in poly.loop_indices:
                co = verts[mesh_data.loops[li].vertex_index].co
                a = math.atan2(co.y, co.x)
                # Keep polygon UV continuous across the -pi/+pi seam
                if a - ref_a > math.pi:
                    a -= 2.0 * math.pi
                elif a - ref_a < -math.pi:
                    a += 2.0 * math.pi
                u = (a / (2.0 * math.pi)) * auto_uv_scale
                v = co.z * auto_uv_scale
                uv_layer.data[li].uv = (u, v)
        elif uv_mode == "cyl_legs":
            # Independent seamless cylindrical wrap around each leg center (+-0.145, 0.02)
            poly_cx = sum(verts[mesh_data.loops[li].vertex_index].co.x for li in poly.loop_indices) / len(poly.loop_indices)
            leg_cx = 0.145 if poly_cx >= 0.0 else -0.145
            poly_cy = sum(verts[mesh_data.loops[li].vertex_index].co.y for li in poly.loop_indices) / len(poly.loop_indices)
            ref_a = math.atan2(poly_cy - 0.02, poly_cx - leg_cx)
            for li in poly.loop_indices:
                co = verts[mesh_data.loops[li].vertex_index].co
                a = math.atan2(co.y - 0.02, co.x - leg_cx)
                if a - ref_a > math.pi:
                    a -= 2.0 * math.pi
                elif a - ref_a < -math.pi:
                    a += 2.0 * math.pi
                u = (a / (2.0 * math.pi)) * auto_uv_scale * 0.65
                v = co.z * auto_uv_scale
                uv_layer.data[li].uv = (u, v)
        else:
            n = poly.normal
            ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
            for li in poly.loop_indices:
                co = verts[mesh_data.loops[li].vertex_index].co
                if az >= ax and az >= ay:
                    u, v = co.x, co.y
                elif ax >= ay and ax >= az:
                    u, v = co.y, co.z
                else:
                    u, v = co.x, co.z
                uv_layer.data[li].uv = (u * auto_uv_scale, v * auto_uv_scale)

    obj.select_set(False)
    return obj


def loft_tube_rings(
    bm: bmesh.types.BMesh,
    rings: list[list[Vector]],
    close_loop: bool = True,
    cap_start: bool = False,
    cap_end: bool = False,
) -> list[list[bmesh.types.BMVert]]:
    bm_rings = [[bm.verts.new(p) for p in ring] for ring in rings]
    n_seg = len(bm_rings[0])
    for r_idx in range(len(bm_rings) - 1):
        r0 = bm_rings[r_idx]
        r1 = bm_rings[r_idx + 1]
        max_j = n_seg if close_loop else n_seg - 1
        for j in range(max_j):
            jn = (j + 1) % n_seg
            try:
                bm.faces.new((r0[j], r0[jn], r1[jn], r1[j]))
            except ValueError:
                pass

    if cap_start and close_loop and n_seg >= 3:
        center = sum((v.co for v in bm_rings[0]), Vector()) / n_seg
        cv = bm.verts.new(center)
        for j in range(n_seg):
            jn = (j + 1) % n_seg
            try:
                bm.faces.new((cv, bm_rings[0][jn], bm_rings[0][j]))
            except ValueError:
                pass

    if cap_end and close_loop and n_seg >= 3:
        center = sum((v.co for v in bm_rings[-1]), Vector()) / n_seg
        cv = bm.verts.new(center)
        for j in range(n_seg):
            jn = (j + 1) % n_seg
            try:
                bm.faces.new((cv, bm_rings[-1][j], bm_rings[-1][jn]))
            except ValueError:
                pass

    return bm_rings


def add_rounded_box(
    bm: bmesh.types.BMesh,
    center: Vector,
    size: Vector,
    rot_euler: Euler | None = None,
    bevel_width: float = 0.005,
    bevel_segments: int = 2,
) -> list[bmesh.types.BMVert]:
    mat = Matrix.Translation(center)
    if rot_euler is not None:
        mat = mat @ rot_euler.to_matrix().to_4x4()
    mat = mat @ Matrix.Diagonal((size.x, size.y, size.z, 1.0))
    ret = bmesh.ops.create_cube(bm, size=1.0, matrix=mat)
    verts = ret["verts"]
    edges = list({e for v in verts for e in v.link_edges})
    if bevel_width > 0.0:
        bmesh.ops.bevel(bm, geom=edges, offset=bevel_width, segments=bevel_segments, affect="EDGES", clamp_overlap=True)
    return verts


def ortho_frame(tangent: Vector, up_hint: Vector = Vector((0.0, 0.0, 1.0))) -> tuple[Vector, Vector, Vector]:
    t = tangent.normalized()
    if abs(t.dot(up_hint)) > 0.94:
        up_hint = Vector((0.0, -1.0, 0.0))
    right = t.cross(up_hint).normalized()
    up = right.cross(t).normalized()
    return t, right, up


def sample_bone_chain(
    points: list[Vector],
    radii_xy: list[tuple[float, float]],
    n_radial: int = 20,
    fold_amp: float = 0.0,
    fold_freq: float = 5.0,
    phase: float = 0.0,
) -> list[list[Vector]]:
    rings: list[list[Vector]] = []
    n_pts = len(points)
    for i in range(n_pts):
        p = points[i]
        if i == 0:
            tan = points[1] - points[0]
        elif i == n_pts - 1:
            tan = points[-1] - points[-2]
        else:
            tan = points[i + 1] - points[i - 1]
        _, r_axis, u_axis = ortho_frame(tan)
        rx, ry = radii_xy[i]
        t_frac = i / max(1, n_pts - 1)
        ring: list[Vector] = []
        for j in range(n_radial):
            ang = 2.0 * math.pi * j / n_radial
            fold = 1.0
            if fold_amp > 0.0:
                fold += fold_amp * math.sin(ang * 3.0 + t_frac * fold_freq * math.pi + phase) * math.sin(t_frac * math.pi)
                fold += (fold_amp * 0.45) * math.cos(ang * 5.0 - t_frac * fold_freq * 1.4 * math.pi)
            ring.append(p + (r_axis * (math.cos(ang) * rx) + u_axis * (math.sin(ang) * ry)) * fold)
        rings.append(ring)
    return rings


# ---------------------------------------------------------------------------
# 1. Head, Seamless Upper Chest/Neck, Hooded Eyes, Natural Hair, Beard & Cowboy Hat
# ---------------------------------------------------------------------------

def build_head_beard_and_cowboy_hat(mats: dict[str, bpy.types.Material]) -> list[tuple[bpy.types.Object, str]]:
    out: list[tuple[bpy.types.Object, str]] = []

    # A. Solid muscular Upper-Chest -> Trapezius -> Thick Neck running continuously into skull base (ZERO pinch!)
    bm = bmesh.new()
    n_u = 44
    n_v = 30
    head_center = Vector((0.0, 0.032, 1.716))

    chest_neck_profile = [
        (1.380, 0.025, 0.178, 0.132),
        (1.425, 0.033, 0.168, 0.122),
        (1.468, 0.041, 0.146, 0.106),
        (1.505, 0.047, 0.112, 0.088),
        (1.536, 0.049, 0.084, 0.076),
        (1.568, 0.047, 0.073, 0.072),
        (1.602, 0.044, 0.070, 0.071),
        (1.638, 0.042, 0.068, 0.070),  # embeds solidly into jaw & occiput base!
        (1.676, 0.040, 0.062, 0.064),
    ]
    neck_rings: list[list[Vector]] = []
    for z_val, cy, rx, ry in chest_neck_profile:
        ring = []
        for j in range(n_u):
            ang = 2.0 * math.pi * j / n_u
            ca, sa = math.cos(ang), math.sin(ang)
            scm = 0.003 * math.exp(-((abs(ca) - 0.62) ** 2) / 0.07) if (sa < 0.2 and 1.51 < z_val < 1.63) else 0.0
            ring.append(Vector((ca * (rx + scm), cy + sa * ry, z_val)))
        neck_rings.append(ring)
    loft_tube_rings(bm, neck_rings, close_loop=True, cap_start=True, cap_end=True)

    # Head cranial & facial relief mesh seated cleanly over the muscular neck (zero pinch!)
    head_rings: list[list[Vector]] = []
    for iv in range(n_v):
        v_t = iv / (n_v - 1)
        phi = -0.44 * math.pi + v_t * (0.93 * math.pi)
        cp = math.cos(phi)
        sp = math.sin(phi)
        ring = []
        for j in range(n_u):
            ang = 2.0 * math.pi * j / n_u
            ca, sa = math.cos(ang), math.sin(ang)
            front_ang = math.atan2(ca, -sa)

            rx = 0.085 * (0.95 + 0.07 * math.sin(v_t * math.pi))
            ry = 0.101 * (0.95 + 0.08 * max(0.0, sa))
            rz = 0.114

            if sp < 0.0:
                jaw_t = min(1.0, -sp / 0.85)
                jaw_corner = math.exp(-((abs(front_ang) - 0.88) ** 2) / 0.20) * (1.0 - jaw_t * 0.35)
                rx *= (1.0 - 0.13 * jaw_t + 0.10 * jaw_corner)
                ry *= (1.0 - 0.08 * jaw_t)
                chin = math.exp(-(front_ang ** 2) / 0.22) * math.exp(-((v_t - 0.13) ** 2) / 0.014)
                ry += 0.015 * chin

            x = ca * cp * rx
            y = sa * cp * ry
            z = sp * rz

            if sa < 0.1:
                # Deep orbital eye sockets
                eye_l = math.exp(-(((front_ang - 0.36) ** 2) / 0.030 + ((v_t - 0.505) ** 2) / 0.0044))
                eye_r = math.exp(-(((front_ang + 0.36) ** 2) / 0.030 + ((v_t - 0.505) ** 2) / 0.0044))
                y += 0.0165 * (eye_l + eye_r)

                # Rugged low-set brow ridge
                brow = math.exp(-((front_ang ** 2) / 0.48 + ((v_t - 0.585) ** 2) / 0.0034))
                y -= 0.0115 * brow

                # Nose bridge, straight masculine dorsum, tip & nostrils
                nose_bridge = math.exp(-((front_ang ** 2) / 0.013)) * float(np.clip((0.57 - v_t) / 0.21, 0.0, 1.0) * np.clip((v_t - 0.32) / 0.06, 0.0, 1.0))
                nose_tip = math.exp(-((front_ang ** 2) / 0.020 + ((v_t - 0.365) ** 2) / 0.0018))
                alae = (
                    math.exp(-(((front_ang - 0.14) ** 2) / 0.0065 + ((v_t - 0.355) ** 2) / 0.0010))
                    + math.exp(-(((front_ang + 0.14) ** 2) / 0.0065 + ((v_t - 0.355) ** 2) / 0.0010))
                )
                y -= (0.0185 * nose_bridge + 0.0225 * nose_tip + 0.009 * alae)
                z -= 0.0035 * nose_tip

                # Cheekbones
                cheek = (
                    math.exp(-(((front_ang - 0.56) ** 2) / 0.065 + ((v_t - 0.415) ** 2) / 0.0075))
                    + math.exp(-(((front_ang + 0.56) ** 2) / 0.065 + ((v_t - 0.415) ** 2) / 0.0075))
                )
                y -= 0.008 * cheek
                x += (0.0045 if ca >= 0 else -0.0045) * cheek

            if sa > 0.3 and v_t < 0.35:
                y -= 0.012 * (0.35 - v_t) * sa

            ring.append(head_center + Vector((x, y, z)))
        head_rings.append(ring)

    loft_tube_rings(bm, head_rings, close_loop=True, cap_start=True, cap_end=True)

    # Sculpted upper & lower eyelids framing clear masculine eyes
    for sx in (-1.0, 1.0):
        ep = Vector((sx * 0.0305, -0.0442, 1.714))
        # Upper eyelid arch (clean natural opening, not overly squinty)
        ul_pts = [
            ep + Vector((-sx * 0.0135, -0.0055, 0.0015)),
            ep + Vector((-sx * 0.005, -0.0115, 0.0078)),
            ep + Vector((sx * 0.005, -0.011, 0.0073)),
            ep + Vector((sx * 0.0135, -0.0035, 0.0010)),
        ]
        loft_tube_rings(bm, sample_bone_chain(ul_pts, [(0.0030, 0.0040), (0.0040, 0.0050), (0.0040, 0.0050), (0.0028, 0.0038)], n_radial=10), True, True, True)
        # Lower eyelid rim
        ll_pts = [
            ep + Vector((-sx * 0.0125, -0.0050, -0.0020)),
            ep + Vector((-sx * 0.004, -0.0102, -0.0068)),
            ep + Vector((sx * 0.005, -0.0098, -0.0063)),
            ep + Vector((sx * 0.0125, -0.0030, -0.0015)),
        ]
        loft_tube_rings(bm, sample_bone_chain(ll_pts, [(0.0024, 0.0032), (0.0032, 0.0038), (0.0030, 0.0036), (0.0023, 0.0030)], n_radial=10), True, True, True)

    # Ears integrated cleanly into the same skin object
    for sx in (-1.0, 1.0):
        ear_pts = [
            Vector((sx * 0.080, 0.028, 1.674)),
            Vector((sx * 0.090, 0.034, 1.689)),
            Vector((sx * 0.093, 0.038, 1.707)),
            Vector((sx * 0.090, 0.034, 1.724)),
            Vector((sx * 0.081, 0.026, 1.730)),
        ]
        ear_rad = [(0.0065, 0.0085), (0.0075, 0.012), (0.0068, 0.013), (0.0068, 0.011), (0.0058, 0.008)]
        loft_tube_rings(bm, sample_bone_chain(ear_pts, ear_rad, n_radial=12), True, True, True)

    out.append((finalize_mesh_object("Cowboy_HeadNeckChest", bm, mats["Skin"], subsurf_levels=1, auto_uv_scale=3.5, uv_mode="cyl_z"), "head_neck"))

    # B. Deep-Set Eyes (realistic dark brown iris + subtle sclera tucked behind eyelids)
    bm_sclera = bmesh.new()
    bm_iris = bmesh.new()
    for sx in (-1.0, 1.0):
        ep = Vector((sx * 0.0305, -0.0442, 1.714))
        bmesh.ops.create_uvsphere(bm_sclera, u_segments=16, v_segments=12, radius=0.0114, matrix=Matrix.Translation(ep))
        bmesh.ops.create_uvsphere(bm_iris, u_segments=16, v_segments=12, radius=0.0073, matrix=Matrix.Translation(ep + Vector((0.0, -0.0064, 0.0))))
    out.append((finalize_mesh_object("Cowboy_EyesSclera", bm_sclera, mats["EyeSclera"], subsurf_levels=0), "head"))
    out.append((finalize_mesh_object("Cowboy_EyesIris", bm_iris, mats["EyeIris"], subsurf_levels=0), "head"))

    # C. Tight-Fitting Rugged Full Beard, Integrated Mustache, Eyebrows & Natural Back/Side Haircap under Hat
    bm_beard = bmesh.new()
    # Jaw-hugging full beard ending cleanly at the cheek/jaw corner (NEVER pokes out behind the neck!)
    beard_levels = [
        # (z, center_y, rx, ry, half_angle_rad, chin_drop)
        (1.600, 0.022, 0.046, 0.052, 0.68, 0.006),  # neatly tucked under chin into muscular throat
        (1.612, 0.022, 0.064, 0.075, 0.86, 0.011),  # rounded full masculine chin
        (1.636, 0.026, 0.076, 0.085, 1.04, 0.005),
        (1.662, 0.029, 0.082, 0.083, 1.15, 0.000),
        (1.682, 0.031, 0.084, 0.075, 1.24, 0.000),
    ]
    n_arc = 28
    b_rings: list[list[Vector]] = []
    for iz, (zv, cy, rx, ry, half_a, c_drop) in enumerate(beard_levels):
        ring = []
        for j in range(n_arc):
            u = j / (n_arc - 1)
            fa = -half_a + u * (2.0 * half_a)
            mouth_in = math.exp(-(fa ** 2) / 0.055) if iz == 3 else 0.0
            tuft = 1.0 + 0.035 * math.sin(fa * 16.0 + iz * 1.1)
            edge_taper = math.sin(u * math.pi) ** 0.45
            rad_x = rx * (0.97 + 0.05 * edge_taper * tuft)
            rad_y = ry * (0.96 + 0.06 * edge_taper * tuft) - 0.008 * mouth_in
            x = math.sin(fa) * rad_x
            y = cy - math.cos(fa) * rad_y
            z = zv - c_drop * math.exp(-(fa ** 2) / 0.28)
            ring.append(Vector((x, y, z)))
        b_rings.append(ring)
    loft_tube_rings(bm_beard, b_rings, close_loop=False, cap_start=False, cap_end=False)

    # Natural integrated mustache curving downward cleanly into the beard cheeks
    mst_pts = [
        Vector((-0.044, -0.036, 1.640)),
        Vector((-0.028, -0.056, 1.654)),
        Vector((-0.012, -0.065, 1.662)),
        Vector((0.0, -0.067, 1.663)),
        Vector((0.012, -0.065, 1.662)),
        Vector((0.028, -0.056, 1.654)),
        Vector((0.044, -0.036, 1.640)),
    ]
    mst_rad = [(0.006, 0.006), (0.0075, 0.008), (0.008, 0.009), (0.0072, 0.008), (0.008, 0.009), (0.0075, 0.008), (0.006, 0.006)]
    loft_tube_rings(bm_beard, sample_bone_chain(mst_pts, mst_rad, n_radial=12), True, True, True)

    # Eyebrows (low-set over brow ridge)
    for sx in (-1.0, 1.0):
        eb_pts = [
            Vector((sx * 0.011, -0.060, 1.729)),
            Vector((sx * 0.030, -0.057, 1.733)),
            Vector((sx * 0.048, -0.045, 1.731)),
            Vector((sx * 0.058, -0.032, 1.725)),
        ]
        eb_rad = [(0.0038, 0.0044), (0.0044, 0.0050), (0.0038, 0.0044), (0.0024, 0.0028)]
        loft_tube_rings(bm_beard, sample_bone_chain(eb_pts, eb_rad, n_radial=10), True, True, True)

    # Natural tapered back/side haircut hugging skull & nape tightly (zero back overhang!)
    hair_levels = [
        (1.608, 0.045, 0.066, 0.071, 0.24 * math.pi, 0.76 * math.pi),   # hugs muscular nape cleanly
        (1.645, 0.044, 0.076, 0.088, 0.12 * math.pi, 0.88 * math.pi),   # behind ears
        (1.686, 0.040, 0.084, 0.100, -0.04 * math.pi, 1.04 * math.pi),  # above ears
        (1.725, 0.036, 0.088, 0.106, -0.14 * math.pi, 1.14 * math.pi),  # temples
        (1.762, 0.034, 0.088, 0.106, -0.35 * math.pi, 1.35 * math.pi),  # tucked smoothly under hatband
        (1.790, 0.034, 0.072, 0.088, -0.45 * math.pi, 1.45 * math.pi),
    ]
    h_rings = []
    for zv, cy, rx, ry, a0, a1 in hair_levels:
        ring = []
        for j in range(24):
            u = j / 23.0
            ang = a0 + u * (a1 - a0)
            tuft = 1.0 + 0.02 * math.sin(ang * 16.0)
            ring.append(Vector((math.cos(ang) * rx * tuft, cy + math.sin(ang) * ry * tuft, zv)))
        h_rings.append(ring)
    loft_tube_rings(bm_beard, h_rings, close_loop=False, cap_start=False, cap_end=False)

    # Sideburn strips connecting temples cleanly down into the beard cheeks in front of ears
    for sx in (-1.0, 1.0):
        sb_pts = [
            Vector((sx * 0.078, 0.015, 1.745)),
            Vector((sx * 0.080, 0.014, 1.710)),
            Vector((sx * 0.080, 0.014, 1.675)),
        ]
        loft_tube_rings(bm_beard, sample_bone_chain(sb_pts, [(0.009, 0.013), (0.009, 0.014), (0.009, 0.013)], n_radial=10), True, True, True)

    out.append((
        finalize_mesh_object("Cowboy_BeardHair", bm_beard, mats["BeardHair"], subsurf_levels=1, solidify_thickness=0.006, solidify_offset=0.25, auto_uv_scale=6.0, uv_mode="cyl_z"),
        "head",
    ))

    # D. Classic Felt Cowboy Hat (Cattleman Crease + Curved Side-Up Brim + Leather Hatband + Silver Buckle)
    bm_hat = bmesh.new()
    n_hat = 48
    hat_cy = 0.032
    hat_z0 = 1.758

    crown_levels = [
        (0.000, 0.095, 0.114, 0.00),
        (0.032, 0.093, 0.112, 0.12),
        (0.068, 0.089, 0.107, 0.35),
        (0.105, 0.083, 0.101, 0.72),
        (0.130, 0.073, 0.089, 1.00),
        (0.134, 0.044, 0.056, 1.00),
        (0.117, 0.015, 0.022, 1.00),
    ]
    c_rings: list[list[Vector]] = []
    for dz, rx, ry, crease_w in crown_levels:
        ring = []
        for j in range(n_hat):
            ang = 2.0 * math.pi * j / n_hat
            ca, sa = math.cos(ang), math.sin(ang)
            pinch = 1.0 - 0.16 * crease_w * max(0.0, -sa) * (ca * ca)
            x = ca * rx * pinch
            y = hat_cy + sa * ry
            z = hat_z0 + dz
            if crease_w > 0.5:
                center_dip = math.exp(-((ca * 2.2) ** 2))
                z -= 0.022 * crease_w * center_dip * (0.4 + 0.6 * (dz / 0.134))
            z -= 0.012 * (-sa)
            ring.append(Vector((x, y, z)))
        c_rings.append(ring)
    loft_tube_rings(bm_hat, c_rings, close_loop=True, cap_start=False, cap_end=True)

    brim_radii = [
        (0.094, 0.113, 0.00),
        (0.130, 0.148, 0.32),
        (0.170, 0.188, 0.70),
        (0.204, 0.220, 1.00),
    ]
    brim_rings: list[list[Vector]] = []
    for rx, ry, b_t in brim_radii:
        ring = []
        for j in range(n_hat):
            ang = 2.0 * math.pi * j / n_hat
            ca, sa = math.cos(ang), math.sin(ang)
            side_curl = (ca * ca) * (b_t ** 1.35) * 0.058
            front_back_dip = (sa * sa) * (b_t ** 1.2) * 0.024
            front_extra_dip = max(0.0, -sa) * b_t * 0.012
            z = hat_z0 - 0.012 * (-sa) + side_curl - front_back_dip - front_extra_dip
            ring.append(Vector((ca * rx, hat_cy + sa * ry, z)))
        brim_rings.append(ring)
    loft_tube_rings(bm_hat, brim_rings, close_loop=True, cap_start=False, cap_end=False)

    out.append((
        finalize_mesh_object("Cowboy_Hat", bm_hat, mats["HatFelt"], subsurf_levels=1, solidify_thickness=0.0055, solidify_offset=1.0, auto_uv_scale=3.0, uv_mode="cyl_z"),
        "head",
    ))

    bm_band = bmesh.new()
    band_rings = []
    for dz, rad_s in ((0.002, 1.02), (0.024, 1.01)):
        ring = []
        for j in range(n_hat):
            ang = 2.0 * math.pi * j / n_hat
            ca, sa = math.cos(ang), math.sin(ang)
            ring.append(Vector((ca * 0.095 * rad_s, hat_cy + sa * 0.114 * rad_s, hat_z0 + dz - 0.012 * (-sa))))
        band_rings.append(ring)
    loft_tube_rings(bm_band, band_rings, close_loop=True, cap_start=False, cap_end=False)
    out.append((finalize_mesh_object("Cowboy_Hatband", bm_band, mats["DarkLeather"], subsurf_levels=1, solidify_thickness=0.004, auto_uv_scale=5.0, uv_mode="cyl_z"), "head"))

    bm_hb = bmesh.new()
    add_rounded_box(bm_hb, Vector((0.100, hat_cy - 0.012, hat_z0 + 0.012)), Vector((0.008, 0.024, 0.026)), Euler((0.0, 0.0, 0.12)), 0.002, 1)
    out.append((finalize_mesh_object("Cowboy_HatBuckle", bm_hb, mats["Silver"], subsurf_levels=0), "head"))
    return out


# ---------------------------------------------------------------------------
# 2. Stocky Torso, White Undershirt, Natural-Shoulder Open Western Shirt & Seamless Forearms/Hands
# ---------------------------------------------------------------------------

def build_stocky_torso_tank_and_shirt(
    bone_pos: dict[str, Vector],
    mats: dict[str, bpy.types.Material],
) -> list[tuple[bpy.types.Object, str]]:
    out: list[tuple[bpy.types.Object, str]] = []

    # A. White Ribbed Cotton Undershirt (Белая майка) — sturdy muscular chest & waist
    bm_tank = bmesh.new()
    tank_profile = [
        (0.950, 0.012, 0.186, 0.132),
        (1.045, 0.009, 0.184, 0.132),
        (1.160, 0.012, 0.198, 0.144),
        (1.280, 0.018, 0.218, 0.156),
        (1.390, 0.028, 0.228, 0.154),
        (1.474, 0.042, 0.188, 0.125),
        (1.515, 0.050, 0.115, 0.088),
    ]
    n_t = 40
    t_rings = []
    for iz, (zv, cy, rx, ry) in enumerate(tank_profile):
        ring = []
        for j in range(n_t):
            ang = 2.0 * math.pi * j / n_t
            ca, sa = math.cos(ang), math.sin(ang)
            sq = 1.0 + 0.055 * math.cos(4.0 * ang)
            pec = 0.0
            if iz in (3, 4) and sa < -0.2:
                pec = 0.014 * (math.exp(-((ca - 0.42) ** 2) / 0.12) + math.exp(-((ca + 0.42) ** 2) / 0.12))
            z_neck = zv
            if iz == 6 and sa < -0.1:
                z_neck -= 0.072 * max(0.0, -sa - 0.1)
            elif iz == 5 and sa < -0.35:
                z_neck -= 0.026 * max(0.0, -sa - 0.35)
            ring.append(Vector((ca * rx * sq, cy + sa * (ry + pec) * sq, z_neck)))
        t_rings.append(ring)
    loft_tube_rings(bm_tank, t_rings, close_loop=True, cap_start=True, cap_end=False)
    out.append((finalize_mesh_object("Cowboy_WhiteUndershirt", bm_tank, mats["WhiteTank"], subsurf_levels=1, solidify_thickness=0.004, auto_uv_scale=3.8, uv_mode="cyl_z"), "torso"))

    # B. Open Western Plaid Shirt — clean natural sloped shoulders (NO football shoulder pads!)
    bm_shirt = bmesh.new()
    shirt_profile = [
        (0.925, 0.017, 0.226, 0.158, 0.106),  # sits cleanly at belt/upper hip so back jeans pockets never clip!
        (0.985, 0.015, 0.218, 0.153, 0.100),
        (1.065, 0.013, 0.212, 0.150, 0.094),
        (1.175, 0.016, 0.224, 0.158, 0.090),
        (1.290, 0.022, 0.244, 0.172, 0.088),
        (1.400, 0.032, 0.254, 0.168, 0.084),  # full broad chest / shoulder girth
        (1.478, 0.044, 0.236, 0.144, 0.076),  # smooth natural sloped shoulder line!
        (1.522, 0.052, 0.172, 0.114, 0.068),  # trapezius slope into collar
        (1.542, 0.055, 0.108, 0.088, 0.062),  # collar base
    ]
    n_sh = 44
    sh_rings = []
    placket_left_pts: list[Vector] = []
    for iz, (zv, cy, rx, ry, open_half_x) in enumerate(shirt_profile):
        ring = []
        gap_ang = math.asin(min(0.75, open_half_x / max(0.06, rx)))
        a_start = -math.pi * 0.5 + gap_ang
        a_end = math.pi * 1.5 - gap_ang
        for j in range(n_sh):
            u = j / (n_sh - 1)
            ang = a_start + u * (a_end - a_start)
            ca, sa = math.cos(ang), math.sin(ang)
            sq = 1.0 + 0.045 * math.cos(4.0 * ang)
            fold = 1.0 + 0.013 * math.sin(ang * 7.0 + iz * 1.2) + 0.008 * math.cos(ang * 11.0 - iz * 0.9)
            hem_curve = 0.020 * (ca * ca) if iz == 0 else 0.0
            pt = Vector((ca * rx * sq * fold, cy + sa * ry * sq * fold, zv + hem_curve))
            ring.append(pt)
        sh_rings.append(ring)
        # Save exact left-front placket edge point for flush snap-button placement!
        placket_left_pts.append(ring[1])
    loft_tube_rings(bm_shirt, sh_rings, close_loop=False, cap_start=False, cap_end=False)

    # Folded Western Shirt Collar framing the muscular neck cleanly
    col_rings = []
    col_profile = [
        (1.535, 0.051, 0.090, 0.079),
        (1.576, 0.052, 0.088, 0.078),
        (1.580, 0.055, 0.108, 0.095),
        (1.534, 0.053, 0.136, 0.112),
    ]
    for iz, (zv, cy, rx, ry) in enumerate(col_profile):
        ring = []
        a_start = -math.pi * 0.5 + 0.44
        a_end = math.pi * 1.5 - 0.44
        for j in range(28):
            u = j / 27.0
            ang = a_start + u * (a_end - a_start)
            ca, sa = math.cos(ang), math.sin(ang)
            point_dip = -0.026 * max(0.0, -sa - 0.2) if iz == 3 else 0.0
            ring.append(Vector((ca * rx, cy + sa * ry, zv + point_dip)))
        col_rings.append(ring)
    loft_tube_rings(bm_shirt, col_rings, close_loop=False, cap_start=False, cap_end=False)

    # Sleeves built as a dedicated mesh so torso sides NEVER stick to arm bones during animation!
    bm_sleeves = bmesh.new()
    for side, sgn in (("l", 1.0), ("r", -1.0)):
        sh = bone_pos[f"upperarm_{side}"]
        el = bone_pos[f"lowerarm_{side}"]
        wr = bone_pos[f"hand_{side}"]

        # Start slightly lower & recessed inside the broad shoulder silhouette -> natural armhole transition!
        sh_root = Vector((sgn * 0.165, 0.068, 1.430))
        sh_deltoid = Vector((sgn * 0.215, 0.085, 1.418))
        u_mid1 = sh_deltoid.lerp(el, 0.34)
        u_mid2 = sh_deltoid.lerp(el, 0.72)

        slv_pts = [sh_root, sh_deltoid, u_mid1, u_mid2, el, el.lerp(wr, 0.24)]
        slv_rad = [
            (0.082, 0.086),
            (0.084, 0.086),
            (0.080, 0.078),
            (0.075, 0.072),
            (0.071, 0.068),
            (0.070, 0.066),
        ]
        loft_tube_rings(bm_sleeves, sample_bone_chain(slv_pts, slv_rad, n_radial=24, fold_amp=0.036, fold_freq=4.5, phase=sgn * 0.5), True, True, False)

        # Rolled-up shirt cuff band around upper forearm
        cuff_pts = [el.lerp(wr, 0.19), el.lerp(wr, 0.25), el.lerp(wr, 0.31), el.lerp(wr, 0.34)]
        cuff_rad = [(0.071, 0.068), (0.076, 0.073), (0.074, 0.071), (0.065, 0.062)]
        loft_tube_rings(bm_sleeves, sample_bone_chain(cuff_pts, cuff_rad, n_radial=22, fold_amp=0.025), True, False, False)

        # Western chest pocket with flap sitting flush on the curved shirt front
        pk_c = Vector((sgn * 0.150, -0.122, 1.318))
        add_rounded_box(bm_shirt, pk_c, Vector((0.086, 0.018, 0.094)), Euler((0.05, 0.0, sgn * 0.44)), 0.005, 2)
        add_rounded_box(bm_shirt, pk_c + Vector((sgn * 0.004, -0.004, 0.038)), Vector((0.090, 0.020, 0.028)), Euler((0.09, 0.0, sgn * 0.44)), 0.004, 2)

    out.append((
        finalize_mesh_object("Cowboy_WesternShirtTorso", bm_shirt, mats["WesternShirt"], subsurf_levels=1, solidify_thickness=0.005, solidify_offset=1.0, auto_uv_scale=2.5, uv_mode="box"),
        "torso",
    ))
    out.append((
        finalize_mesh_object("Cowboy_WesternShirtSleeves", bm_sleeves, mats["WesternShirt"], subsurf_levels=1, solidify_thickness=0.005, solidify_offset=1.0, auto_uv_scale=2.5, uv_mode="box"),
        "sleeves",
    ))

    # Pearl Western snap buttons anchored directly onto exact placket vertices (zero floating!)
    bm_snap = bmesh.new()
    for iz in (1, 2, 3, 4, 5):
        bp = placket_left_pts[iz] + Vector((0.008, -0.006, 0.0))
        bmesh.ops.create_uvsphere(bm_snap, u_segments=10, v_segments=8, radius=0.0052, matrix=Matrix.Translation(bp))
    for sgn in (-1.0, 1.0):
        bmesh.ops.create_uvsphere(bm_snap, u_segments=10, v_segments=8, radius=0.005, matrix=Matrix.Translation(Vector((sgn * 0.154, -0.135, 1.350))))
    out.append((finalize_mesh_object("Cowboy_ShirtSnaps", bm_snap, mats["Pearl"], subsurf_levels=0), "torso"))

    # C. ONE Seamless Continuous Forearm -> Wrist -> Sculpted Palm + Sturdy Articulated 5-Finger Bare Hands!
    bm_arms = bmesh.new()
    finger_specs = [
        ("index", (0.0124, 0.0114), (0.0106, 0.0098), (0.0090, 0.0084), 0.021),
        ("middle", (0.0130, 0.0120), (0.0112, 0.0102), (0.0094, 0.0086), 0.023),
        ("ring", (0.0120, 0.0110), (0.0102, 0.0094), (0.0086, 0.0080), 0.021),
        ("pinky", (0.0104, 0.0096), (0.0088, 0.0082), (0.0074, 0.0070), 0.017),
        ("thumb", (0.0156, 0.0140), (0.0130, 0.0118), (0.0108, 0.0100), 0.022),
    ]

    for side in ("l", "r"):
        el = bone_pos[f"lowerarm_{side}"]
        wr = bone_pos[f"hand_{side}"]
        idx1 = bone_pos[f"index_01_{side}"]
        mid1 = bone_pos[f"middle_01_{side}"]
        rng1 = bone_pos[f"ring_01_{side}"]
        pnk1 = bone_pos[f"pinky_01_{side}"]
        thm1 = bone_pos[f"thumb_01_{side}"]

        knuckle_c = (idx1 + mid1 + rng1 + pnk1) * 0.25
        hand_dir = (knuckle_c - wr).normalized()
        across_dir = (idx1 - pnk1).normalized()
        palm_norm = hand_dir.cross(across_dir).normalized()

        # Continuous loft from upper forearm through wrist seamlessly into the flat sculpted palm (ZERO wrist seam!)
        arm_hand_stations = [
            (el.lerp(wr, 0.16), 0.058, 0.055, 1.00),
            (el.lerp(wr, 0.34), 0.056, 0.052, 0.98),
            (el.lerp(wr, 0.58), 0.047, 0.042, 0.95),
            (el.lerp(wr, 0.80), 0.039, 0.033, 0.90),
            (wr,                0.035, 0.026, 0.85),
            (wr.lerp(knuckle_c, 0.38), 0.044, 0.023, 0.78),
            (wr.lerp(knuckle_c, 0.76), 0.048, 0.021, 0.76),
            (knuckle_c + hand_dir * 0.006, 0.044, 0.017, 0.78),
        ]
        ah_rings = []
        n_rad = 20
        for p_loc, rw, rt, sq_exp in arm_hand_stations:
            ring = []
            for j in range(n_rad):
                ang = 2.0 * math.pi * j / n_rad
                ca, sa = math.cos(ang), math.sin(ang)
                sx_v = math.copysign(abs(ca) ** sq_exp, ca)
                sy_v = math.copysign(abs(sa) ** sq_exp, sa)
                ring.append(p_loc + across_dir * (sx_v * rw) + palm_norm * (sy_v * rt))
            ah_rings.append(ring)
        loft_tube_rings(bm_arms, ah_rings, True, True, True)

        # Thumb thenar mound web
        loft_tube_rings(bm_arms, sample_bone_chain([wr.lerp(thm1, 0.25), thm1], [(0.021, 0.018), (0.016, 0.014)], n_radial=12), True, True, True)

        for fname, r1, r2, r3, tip_len in finger_specs:
            p1 = bone_pos[f"{fname}_01_{side}"]
            p2 = bone_pos[f"{fname}_02_{side}"]
            p3 = bone_pos[f"{fname}_03_{side}"]
            d_end = (p3 - p2).normalized()
            f_pts = [p1 - (p2 - p1).normalized() * 0.016, p1, p2, p3, p3 + d_end * tip_len, p3 + d_end * (tip_len + 0.005)]
            f_rad = [(r1[0] * 1.15, r1[1] * 1.15), r1, r2, r3, (r3[0] * 0.75, r3[1] * 0.73), (r3[0] * 0.28, r3[1] * 0.28)]
            loft_tube_rings(bm_arms, sample_bone_chain(f_pts, f_rad, n_radial=10), True, True, True)

    out.append((finalize_mesh_object("Cowboy_ForearmsAndHands", bm_arms, mats["Skin"], subsurf_levels=1, auto_uv_scale=4.5, uv_mode="box"), "hands"))
    return out


# ---------------------------------------------------------------------------
# 3. Flared Jeans (Клеш), Western Belt & Buckle, Solid Brown Western Boots + Snug Spurs
# ---------------------------------------------------------------------------

def build_flared_jeans_belt_and_spurred_boots(
    bone_pos: dict[str, Vector],
    mats: dict[str, bpy.types.Material],
) -> list[tuple[bpy.types.Object, str]]:
    out: list[tuple[bpy.types.Object, str]] = []

    # A. Western Leather Belt + Oval Silver & Brass Rodeo Buckle
    bm_belt = bmesh.new()
    bm_buckle = bmesh.new()
    bm_buckle_gold = bmesh.new()
    belt_z = 0.992

    belt_rings = []
    for dz in (-0.025, 0.025):
        ring = []
        for j in range(36):
            ang = 2.0 * math.pi * j / 36
            ca, sa = math.cos(ang), math.sin(ang)
            sq = 1.0 + 0.045 * math.cos(4.0 * ang)
            ring.append(Vector((ca * 0.200 * sq, 0.013 + sa * 0.144 * sq, belt_z + dz)))
        belt_rings.append(ring)
    loft_tube_rings(bm_belt, belt_rings, close_loop=True, cap_start=False, cap_end=False)

    bk_pts = [Vector((0.0, -0.138, belt_z)), Vector((0.0, -0.150, belt_z))]
    loft_tube_rings(bm_buckle, sample_bone_chain(bk_pts, [(0.056, 0.040), (0.050, 0.036)], n_radial=24), True, True, True)
    bk_in = [Vector((0.0, -0.149, belt_z)), Vector((0.0, -0.154, belt_z))]
    loft_tube_rings(bm_buckle_gold, sample_bone_chain(bk_in, [(0.036, 0.024), (0.032, 0.021)], n_radial=20), True, True, True)

    out.append((finalize_mesh_object("Cowboy_LeatherBelt", bm_belt, mats["DarkLeather"], subsurf_levels=1, solidify_thickness=0.007, auto_uv_scale=4.5, uv_mode="cyl_z"), "pelvis"))
    out.append((finalize_mesh_object("Cowboy_BeltBuckleSilver", bm_buckle, mats["Silver"], subsurf_levels=1), "pelvis"))
    out.append((finalize_mesh_object("Cowboy_BeltBuckleBrass", bm_buckle_gold, mats["Brass"], subsurf_levels=1), "pelvis"))

    # B. Flared Indigo Denim Jeans (Клеш джинсы — seamless cylindrical UVs, flat fly, flush back pockets, graceful bell flare!)
    bm_jeans = bmesh.new()
    hip_profile = [
        (1.015, 0.013, 0.194, 0.136),
        (0.958, 0.015, 0.204, 0.140),
        (0.896, 0.019, 0.207, 0.140),
        (0.842, 0.022, 0.190, 0.122),
    ]
    p_rings = []
    for zv, cy, rx, ry in hip_profile:
        ring = []
        for j in range(36):
            ang = 2.0 * math.pi * j / 36
            ca, sa = math.cos(ang), math.sin(ang)
            seat = 1.0 + (0.075 * max(0.0, sa) if zv < 0.96 else 0.0)
            front_flat = 1.0 - (0.14 * max(0.0, -sa) if zv < 0.94 else 0.04 * max(0.0, -sa))
            ring.append(Vector((ca * rx, cy + sa * ry * seat * front_flat, zv)))
        p_rings.append(ring)
    loft_tube_rings(bm_jeans, p_rings, close_loop=True, cap_start=True, cap_end=True)

    # Denim belt loops placed cleanly beside the buckle (visible in shirt opening, zero shirt clipping!)
    for ang_deg in (-108.0, -72.0):
        ang = math.radians(ang_deg)
        ca, sa = math.cos(ang), math.sin(ang)
        sq = 1.0 + 0.045 * math.cos(4.0 * ang)
        lp = Vector((ca * 0.201 * sq, 0.013 + sa * 0.146 * sq, belt_z))
        add_rounded_box(bm_jeans, lp, Vector((0.014, 0.008, 0.054)), Euler((0.0, 0.0, ang + math.pi * 0.5)), 0.002, 1)

    for side, sgn in (("l", 1.0), ("r", -1.0)):
        th = bone_pos[f"thigh_{side}"]
        kn = bone_pos[f"calf_{side}"]
        an = bone_pos[f"foot_{side}"]
        ball = bone_pos[f"ball_{side}"]

        f_dir = Vector((ball.x - an.x, ball.y - an.y, 0.0)).normalized()
        hem_center = Vector((an.x, an.y, 0.072)) + f_dir * 0.022

        leg_pts = [
            th + Vector((sgn * 0.008, 0.006, 0.018)),
            th.lerp(kn, 0.30),
            th.lerp(kn, 0.65),
            kn + Vector((0.0, -0.005, 0.020)),   # fitted knee
            kn + Vector((0.0, -0.004, -0.045)),  # flare starts cleanly below knee
            kn.lerp(hem_center, 0.44),
            kn.lerp(hem_center, 0.76),
            hem_center,
        ]
        # Clean authentic bootcut/flared silhouette (fitted knee -> natural wide denim bell flare)
        leg_rad = [
            (0.114, 0.120),
            (0.106, 0.112),
            (0.094, 0.098),
            (0.082, 0.086),
            (0.085, 0.088),
            (0.101, 0.106),
            (0.120, 0.125),
            (0.132, 0.134),
        ]
        leg_rings = sample_bone_chain(leg_pts, leg_rad, n_radial=32, fold_amp=0.052, fold_freq=4.0, phase=sgn * 0.7)
        # Lift back hem slightly over boot heels so the gleaming spurs are unmistakably visible!
        for ri in (-2, -1):
            lift_scale = 1.0 if ri == -1 else 0.45
            for k, pt in enumerate(leg_rings[ri]):
                back_factor = max(0.0, (pt.y - hem_center.y) / 0.12)
                leg_rings[ri][k] = Vector((pt.x, pt.y, pt.z + 0.048 * back_factor * lift_scale))
        loft_tube_rings(bm_jeans, leg_rings, close_loop=True, cap_start=True, cap_end=False)

        # Back jeans patch pockets seated completely flush against seat slope below shirt hem
        add_rounded_box(bm_jeans, Vector((sgn * 0.088, 0.138, 0.880)), Vector((0.090, 0.008, 0.092)), Euler((-0.10, 0.0, -sgn * 0.26)), 0.003, 2)

    out.append((
        finalize_mesh_object("Cowboy_FlaredJeans", bm_jeans, mats["Denim"], subsurf_levels=1, solidify_thickness=0.005, solidify_offset=1.0, auto_uv_scale=3.2, uv_mode="cyl_legs"),
        "legs",
    ))

    # C. Solid Chestnut-Brown Western Cowboy Boots + Seamless Outsole/Angled Heel + Snug Steel Rowel Spurs!
    bm_boot = bmesh.new()
    bm_sole = bmesh.new()
    bm_spur_metal = bmesh.new()
    bm_spur_strap = bmesh.new()
    bm_spur_buckle = bmesh.new()

    for side, sgn in (("l", 1.0), ("r", -1.0)):
        an = bone_pos[f"foot_{side}"]
        ball = bone_pos[f"ball_{side}"]
        f_dir = Vector((ball.x - an.x, ball.y - an.y, 0.0)).normalized()
        f_right = Vector((-f_dir.y, f_dir.x, 0.0)).normalized()

        heel_xy = Vector((an.x, an.y, 0.0)) - f_dir * 0.044
        arch_xy = Vector((an.x, an.y, 0.0)) + f_dir * 0.032
        mid_xy = Vector((an.x, an.y, 0.0)) + f_dir * 0.072
        ball_xy = Vector((ball.x, ball.y, 0.0)) + f_dir * 0.022
        toe_xy = Vector((ball.x, ball.y, 0.0)) + f_dir * 0.098

        # 1. Boot ankle shaft seamlessly seated into heel counter (tight lower collar -> no crease!)
        shaft_pts = [
            Vector((an.x, an.y, 0.048)) + f_dir * 0.008,
            Vector((an.x, an.y, 0.125)) + f_dir * 0.004,
            Vector((an.x, an.y, 0.215)) - f_dir * 0.006,
        ]
        loft_tube_rings(bm_boot, sample_bone_chain(shaft_pts, [(0.045, 0.056), (0.050, 0.058), (0.055, 0.062)], n_radial=22), True, True, True)

        # 2. Boot leather vamp seated SOLIDLY into the sole welt (z_min = 0.011 -> ZERO floating gap!)
        vamp_stations = [
            (heel_xy + Vector((0.0, 0.0, 0.062)), 0.044, 0.036, 0.034),
            (arch_xy + Vector((0.0, 0.0, 0.056)), 0.045, 0.040, 0.022),
            (mid_xy + Vector((0.0, 0.0, 0.048)),  0.049, 0.036, 0.013),
            (ball_xy + Vector((0.0, 0.0, 0.036)), 0.054, 0.029, 0.011),
            (toe_xy - f_dir * 0.018 + Vector((0.0, 0.0, 0.028)), 0.036, 0.020, 0.012),
            (toe_xy + f_dir * 0.010 + Vector((0.0, 0.0, 0.024)), 0.017, 0.011, 0.015),
        ]
        v_rings = []
        for p_loc, rw, rh, z_floor in vamp_stations:
            ring = []
            for j in range(20):
                ang = 2.0 * math.pi * j / 20
                ca, sa = math.cos(ang), math.sin(ang)
                z_val = (p_loc.z + sa * rh) if sa >= 0 else max(z_floor, p_loc.z + sa * rh * 0.85)
                ring.append(Vector((p_loc.x + f_right.x * (ca * rw), p_loc.y + f_right.y * (ca * rw), z_val)))
            v_rings.append(ring)
        loft_tube_rings(bm_boot, v_rings, True, True, True)

        # 3. Solid continuous Western Leather Outsole + Crisp Angled Stacked Cowboy Heel (ZERO gap!)
        sole_stations = [
            # (xy, half_width, z_bottom, z_top)
            (heel_xy - f_dir * 0.012, 0.042, 0.000, 0.040),
            (heel_xy + f_dir * 0.026, 0.043, 0.000, 0.038),  # crisp heel breast drop!
            (arch_xy + f_dir * 0.010, 0.038, 0.014, 0.030),  # raised Western arch shank
            (mid_xy,                  0.048, 0.004, 0.020),
            (ball_xy,                 0.058, 0.000, 0.017),  # flat forefoot contact on ground
            (toe_xy - f_dir * 0.010,  0.042, 0.002, 0.017),
            (toe_xy + f_dir * 0.014,  0.022, 0.006, 0.018),  # subtle cowboy toe spring!
        ]
        s_rings = []
        for p_xy, rw, z_bot, z_top in sole_stations:
            zc = 0.5 * (z_bot + z_top)
            zh = 0.5 * (z_top - z_bot)
            ring = []
            for j in range(18):
                ang = 2.0 * math.pi * j / 18
                ca, sa = math.cos(ang), math.sin(ang)
                sx_v = math.copysign(abs(ca) ** 0.55, ca)
                sy_v = math.copysign(abs(sa) ** 0.55, sa)
                pt = p_xy + f_right * (sx_v * rw) + Vector((0.0, 0.0, zc + sy_v * zh))
                ring.append(pt)
            s_rings.append(ring)
        loft_tube_rings(bm_sole, s_rings, True, True, True)

        # 4. SNUG Western Steel Rowel Spurs (Шпоры) hugging the heel shelf cleanly!
        spur_z = 0.046
        heel_center = heel_xy + f_dir * 0.018 + Vector((0.0, 0.0, spur_z))

        # Tight U-shaped heel band hugging the boot heel counter
        band_pts = []
        for ib in range(15):
            u = ib / 14.0
            ang = -math.pi * 0.56 + u * (math.pi * 1.12)
            pt = heel_center - f_dir * (math.cos(ang) * 0.045) + f_right * (math.sin(ang) * 0.046)
            band_pts.append(pt)
        loft_tube_rings(bm_spur_metal, sample_bone_chain(band_pts, [(0.0040, 0.0095)] * len(band_pts), n_radial=10), True, True, True)

        # Curved shank extending cleanly behind heel
        shank_start = heel_center - f_dir * 0.044
        shank_mid = shank_start - f_dir * 0.026 + Vector((0.0, 0.0, -0.004))
        shank_end = shank_start - f_dir * 0.052 + Vector((0.0, 0.0, -0.007))
        loft_tube_rings(bm_spur_metal, sample_bone_chain([shank_start, shank_mid, shank_end], [(0.0062, 0.0072), (0.0050, 0.0056), (0.0046, 0.0050)], n_radial=10), True, True, True)

        # 8-point starburst rowel wheel
        rowel_center = shank_end - f_dir * 0.010
        loft_tube_rings(bm_spur_metal, sample_bone_chain([rowel_center - f_right * 0.0032, rowel_center + f_right * 0.0032], [(0.0095, 0.0095)] * 2, n_radial=12), True, True, True)
        for k_sp in range(8):
            sa = 2.0 * math.pi * k_sp / 8.0
            sp_dir = (-f_dir * math.cos(sa) + Vector((0.0, 0.0, math.sin(sa)))).normalized()
            loft_tube_rings(bm_spur_metal, sample_bone_chain([rowel_center + sp_dir * 0.007, rowel_center + sp_dir * 0.024], [(0.0032, 0.0020), (0.0006, 0.0006)], n_radial=6), True, True, True)

        # Stitched dark-leather spur straps arching cleanly OVER boot instep + under arch + brass buckle
        strap_l = band_pts[-1]
        strap_r = band_pts[0]
        instep_l = strap_l + f_dir * 0.028 + Vector((0.0, 0.0, 0.036))
        instep_top = Vector((an.x, an.y, 0.104)) + f_dir * 0.054
        instep_r = strap_r + f_dir * 0.028 + Vector((0.0, 0.0, 0.036))
        arch_bot = arch_xy + Vector((0.0, 0.0, 0.012))
        loft_tube_rings(
            bm_spur_strap,
            sample_bone_chain(
                [strap_l, instep_l, instep_top, instep_r, strap_r],
                [(0.0045, 0.009), (0.0045, 0.012), (0.0045, 0.015), (0.0045, 0.012), (0.0045, 0.009)],
                n_radial=10,
            ),
            True,
            True,
            True,
        )
        loft_tube_rings(bm_spur_strap, sample_bone_chain([strap_l, arch_bot, strap_r], [(0.0038, 0.007)] * 3, n_radial=8), True, True, True)
        outer_pt = instep_l if sgn > 0 else instep_r
        add_rounded_box(bm_spur_buckle, outer_pt + f_right * (sgn * 0.005), Vector((0.008, 0.018, 0.018)), None, 0.002, 1)

    out.append((finalize_mesh_object("Cowboy_BrownBoots", bm_boot, mats["ChestnutLeather"], subsurf_levels=1, auto_uv_scale=4.5), "boots"))
    out.append((finalize_mesh_object("Cowboy_BootSolesHeels", bm_sole, mats["BootSole"], subsurf_levels=0), "boots"))
    out.append((finalize_mesh_object("Cowboy_SpursMetal", bm_spur_metal, mats["SpurSteel"], subsurf_levels=0), "boots"))
    out.append((finalize_mesh_object("Cowboy_SpurStraps", bm_spur_strap, mats["DarkLeather"], subsurf_levels=1, auto_uv_scale=5.0), "boots"))
    out.append((finalize_mesh_object("Cowboy_SpurBuckles", bm_spur_buckle, mats["Brass"], subsurf_levels=0), "boots"))
    return out


# ---------------------------------------------------------------------------
# Clean Bone-Aware Skinning
# ---------------------------------------------------------------------------

def _point_seg_dist(p: Vector, a: Vector, b: Vector) -> float:
    ab = b - a
    len_sq = ab.length_squared
    if len_sq < 1e-8:
        return (p - a).length
    t = max(0.0, min(1.0, (p - a).dot(ab) / len_sq))
    return (p - (a + ab * t)).length


def skin_object_to_armature(
    obj: bpy.types.Object,
    arm: bpy.types.Object,
    bone_segs: dict[str, tuple[Vector, Vector]],
    region: str,
) -> None:
    obj.parent = arm
    obj.matrix_parent_inverse = arm.matrix_world.inverted()
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = arm

    vg_map: dict[str, bpy.types.VertexGroup] = {}

    def add_w(bname: str, vidx: int, w: float):
        if bname not in vg_map:
            vg_map[bname] = obj.vertex_groups.new(name=bname)
        vg_map[bname].add([vidx], w, "REPLACE")

    verts = obj.data.vertices

    if region == "head":
        for v in verts:
            add_w("head", v.index, 1.0)
        return
    if region == "pelvis":
        for v in verts:
            w_s1 = max(0.0, min(1.0, (v.co.z - 0.98) / 0.10))
            add_w("pelvis", v.index, 1.0 - w_s1)
            if w_s1 > 0.01:
                add_w("spine_01", v.index, w_s1)
        return

    def assign_by_bones(v: bpy.types.MeshVertex, bone_list: list[str], sharpness: float = 26.0, max_bones: int = 3):
        scored = []
        for bname in bone_list:
            if bname not in bone_segs:
                continue
            a, b = bone_segs[bname]
            scored.append((_point_seg_dist(v.co, a, b), bname))
        scored.sort(key=lambda x: x[0])
        top = scored[:max_bones]
        if not top:
            return
        d_min = top[0][0]
        raw = [(math.exp(-(d - d_min) * sharpness), bn) for d, bn in top]
        total = sum(w for w, _ in raw) + 1e-8
        for w, bn in raw:
            nw = w / total
            if nw >= 0.01:
                add_w(bn, v.index, nw)

    if region == "torso":
        for v in verts:
            assign_by_bones(v, ["pelvis", "spine_01", "spine_02", "spine_03", "neck_01"], sharpness=24.0, max_bones=3)
        return
    if region == "head_neck":
        for v in verts:
            # Lock jaw, face, eyelids, ears & cranium 100% to `head` so eyes/beard/hat never drift during head turns!
            if v.co.z >= 1.602:
                add_w("head", v.index, 1.0)
            elif v.co.z >= 1.545:
                t_head = (v.co.z - 1.545) / (1.602 - 1.545)
                t_head = t_head * t_head * (3.0 - 2.0 * t_head)
                if t_head > 0.01:
                    add_w("head", v.index, t_head)
                if 1.0 - t_head > 0.01:
                    add_w("neck_01", v.index, 1.0 - t_head)
            else:
                assign_by_bones(v, ["spine_02", "spine_03", "neck_01"], sharpness=26.0, max_bones=3)
        return
    if region == "boots":
        for v in verts:
            s = "l" if v.co.x >= 0.0 else "r"
            if v.co.y > 0.03:
                add_w(f"foot_{s}", v.index, 1.0)
            else:
                assign_by_bones(v, [f"calf_{s}", f"foot_{s}", f"ball_{s}"], sharpness=34.0, max_bones=3)
        return
    if region == "legs":
        for v in verts:
            s = "l" if v.co.x >= 0.0 else "r"
            if v.co.z > 0.90:
                assign_by_bones(v, ["pelvis", "spine_01", f"thigh_{s}"], sharpness=24.0, max_bones=3)
            else:
                assign_by_bones(v, [f"thigh_{s}", f"calf_{s}", f"foot_{s}"], sharpness=26.0, max_bones=3)
        return
    if region == "hands":
        for v in verts:
            s = "l" if v.co.x >= 0.0 else "r"
            bones = [f"lowerarm_{s}", f"hand_{s}"]
            for fn in ("index", "middle", "ring", "pinky", "thumb"):
                bones.extend([f"{fn}_01_{s}", f"{fn}_02_{s}", f"{fn}_03_{s}"])
            assign_by_bones(v, bones, sharpness=68.0, max_bones=3)
        return

    # Dedicated sleeves region (zero torso ribcage sticking!)
    if region == "sleeves":
        for v in verts:
            s = "l" if v.co.x >= 0.0 else "r"
            assign_by_bones(v, ["spine_03", f"clavicle_{s}", f"upperarm_{s}", f"lowerarm_{s}"], sharpness=24.0, max_bones=3)
        return

    # Fallback torso/arm split
    for v in verts:
        assign_by_bones(v, ["pelvis", "spine_01", "spine_02", "spine_03", "neck_01"], sharpness=22.0, max_bones=3)


# ---------------------------------------------------------------------------
# Studio Lighting & Multi-Angle Preview Renderer
# ---------------------------------------------------------------------------

def render_studio_previews(preview_dir: Path) -> list[Path]:
    preview_dir.mkdir(parents=True, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    if hasattr(scene.eevee, "taa_render_samples"):
        scene.eevee.taa_render_samples = 24
    scene.render.resolution_x = 960
    scene.render.resolution_y = 1200
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Medium High Contrast"

    world = bpy.data.worlds.new("CowboyStudioWorld")
    scene.world = world
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.17, 0.19, 0.21, 1.0)
        bg.inputs["Strength"].default_value = 0.85

    bm_fl = bmesh.new()
    bmesh.ops.create_grid(bm_fl, x_segments=4, y_segments=4, size=6.0)
    fl_mat = build_pbr_material("StudioFloor", None, (0.13, 0.13, 0.14, 1.0), 0.0, 0.88)
    fl_obj = finalize_mesh_object("_PreviewFloor", bm_fl, fl_mat, subsurf_levels=0)

    def add_area_light(name: str, loc: tuple[float, float, float], target: tuple[float, float, float], energy: float, size: float, color: tuple[float, float, float]):
        ldata = bpy.data.lights.new(name, type="AREA")
        ldata.energy = energy
        ldata.size = size
        ldata.color = color
        lobj = bpy.data.objects.new(name, ldata)
        bpy.context.collection.objects.link(lobj)
        lobj.location = Vector(loc)
        lobj.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
        return lobj

    lights = [
        add_area_light("_KeyLight", (-1.8, -2.5, 2.4), (0.0, 0.0, 1.10), 235.0, 1.6, (1.0, 0.94, 0.86)),
        add_area_light("_FillLight", (2.3, -1.9, 1.7), (0.0, 0.0, 1.05), 95.0, 2.2, (0.78, 0.87, 1.0)),
        add_area_light("_RimLight", (0.7, 2.7, 2.2), (0.0, 0.0, 1.10), 195.0, 1.5, (0.96, 0.98, 1.0)),
        add_area_light("_LowSpurFill", (1.2, 1.6, 0.45), (0.0, 0.10, 0.12), 65.0, 0.8, (1.0, 0.95, 0.88)),
    ]

    cam_data = bpy.data.cameras.new("_PreviewCam")
    cam_obj = bpy.data.objects.new("_PreviewCam", cam_data)
    bpy.context.collection.objects.link(cam_obj)
    scene.camera = cam_obj

    shots = [
        ("01_front.png", (0.0, -3.20, 1.06), (0.0, 0.0, 0.96), 60.0),
        ("02_three_quarter.png", (-2.05, -2.55, 1.16), (0.0, 0.02, 0.96), 60.0),
        ("03_side_profile.png", (2.85, -0.35, 1.06), (0.0, 0.02, 0.96), 58.0),
        ("04_back.png", (0.55, 3.10, 1.08), (0.0, 0.04, 0.96), 60.0),
        ("05_closeup_face_hat_shirt.png", (-0.36, -1.32, 1.56), (0.0, 0.02, 1.54), 78.0),
        ("06_closeup_boots_spurs.png", (0.92, 0.88, 0.26), (0.06, 0.04, 0.12), 62.0),
    ]

    rendered: list[Path] = []
    for filename, cam_loc, look_at, lens in shots:
        cam_data.lens = lens
        cam_obj.location = Vector(cam_loc)
        cam_obj.rotation_euler = (Vector(look_at) - Vector(cam_loc)).to_track_quat("-Z", "Y").to_euler()
        out_path = preview_dir / filename
        scene.render.filepath = str(out_path)
        bpy.ops.render.render(write_still=True)
        rendered.append(out_path)

    for obj in [fl_obj, cam_obj, *lights]:
        bpy.data.objects.remove(obj, do_unlink=True)
    return rendered


# ---------------------------------------------------------------------------
# Main Pipeline
# ---------------------------------------------------------------------------

def main() -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)

    if not REF_FBX_PATH.exists():
        raise FileNotFoundError(f"Reference Epic Skeleton FBX not found: {REF_FBX_PATH}")
    bpy.ops.import_scene.fbx(filepath=str(REF_FBX_PATH))

    arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    arm.name = "Armature"
    for obj in list(bpy.data.objects):
        if obj != arm:
            bpy.data.objects.remove(obj, do_unlink=True)

    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    arm.select_set(False)

    mw = arm.matrix_world
    bone_pos = {b.name: mw @ b.head_local for b in arm.data.bones}

    bone_segs: dict[str, tuple[Vector, Vector]] = {}
    explicit_targets = {
        "pelvis": "spine_01",
        "spine_01": "spine_02",
        "spine_02": "spine_03",
        "spine_03": "neck_01",
        "neck_01": "head",
    }
    for s in ("l", "r"):
        explicit_targets.update({
            f"clavicle_{s}": f"upperarm_{s}",
            f"upperarm_{s}": f"lowerarm_{s}",
            f"lowerarm_{s}": f"hand_{s}",
            f"hand_{s}": f"middle_01_{s}",
            f"thigh_{s}": f"calf_{s}",
            f"calf_{s}": f"foot_{s}",
            f"foot_{s}": f"ball_{s}",
        })
        for fn in ("index", "middle", "ring", "pinky", "thumb"):
            explicit_targets[f"{fn}_01_{s}"] = f"{fn}_02_{s}"
            explicit_targets[f"{fn}_02_{s}"] = f"{fn}_03_{s}"

    for bname, head_pt in bone_pos.items():
        if bname in explicit_targets and explicit_targets[bname] in bone_pos:
            bone_segs[bname] = (head_pt, bone_pos[explicit_targets[bname]])
        elif bname == "head":
            bone_segs[bname] = (head_pt, head_pt + Vector((0.0, 0.0, 0.16)))
        elif bname.startswith("ball_"):
            bone_segs[bname] = (head_pt, head_pt + Vector((0.0, -0.09, 0.0)))
        elif "_03_" in bname:
            prev_name = bname.replace("_03_", "_02_")
            d = (head_pt - bone_pos[prev_name]).normalized() if prev_name in bone_pos else Vector((0.0, 0.0, -1.0))
            bone_segs[bname] = (head_pt, head_pt + d * 0.03)
        else:
            bone_segs[bname] = (head_pt, head_pt + Vector((0.0, 0.0, 0.02)))

    tex = generate_pbr_textures()
    mats = {
        "Denim": build_pbr_material("M_Cowboy_Denim", tex["Denim"], uv_scale=3.0, normal_strength=0.95, sheen=0.18),
        "WesternShirt": build_pbr_material("M_Cowboy_Shirt", tex["WesternShirt"], uv_scale=2.4, normal_strength=0.75, sheen=0.22),
        "WhiteTank": build_pbr_material("M_Cowboy_WhiteTank", tex["WhiteTank"], uv_scale=3.2, normal_strength=0.65, sheen=0.22),
        "ChestnutLeather": build_pbr_material("M_Cowboy_BootsLeather", tex["ChestnutLeather"], uv_scale=2.6, normal_strength=0.90, coat=0.18),
        "DarkLeather": build_pbr_material("M_Cowboy_DarkLeather", tex["DarkLeather"], uv_scale=2.8, normal_strength=0.85, coat=0.12),
        "HatFelt": build_pbr_material("M_Cowboy_HatFelt", tex["HatFelt"], uv_scale=2.5, normal_strength=0.75, sheen=0.40),
        "Skin": build_pbr_material("M_Cowboy_Skin", tex["Skin"], uv_scale=2.5, normal_strength=0.16, subsurface=0.25),
        "BeardHair": build_pbr_material("M_Cowboy_BeardHair", tex["BeardHair"], uv_scale=3.5, normal_strength=0.95, sheen=0.04),
        "EyeSclera": build_pbr_material("M_Cowboy_EyeSclera", None, (0.76, 0.74, 0.72, 1.0), 0.0, 0.08, coat=0.8),
        "EyeIris": build_pbr_material("M_Cowboy_EyeIris", None, (0.095, 0.055, 0.028, 1.0), 0.0, 0.04, coat=1.0),
        "BootSole": build_pbr_material("M_Cowboy_BootSole", None, (0.060, 0.036, 0.022, 1.0), 0.0, 0.74),
        "SpurSteel": build_pbr_material("M_Cowboy_SpurSteel", None, (0.74, 0.75, 0.77, 1.0), 0.94, 0.24),
        "Silver": build_pbr_material("M_Cowboy_Silver", None, (0.80, 0.80, 0.82, 1.0), 0.95, 0.22),
        "Brass": build_pbr_material("M_Cowboy_Brass", None, (0.78, 0.58, 0.22, 1.0), 0.92, 0.28),
        "Pearl": build_pbr_material("M_Cowboy_Pearl", None, (0.90, 0.88, 0.82, 1.0), 0.05, 0.18, coat=0.8),
    }

    parts: list[tuple[bpy.types.Object, str]] = []
    parts.extend(build_head_beard_and_cowboy_hat(mats))
    parts.extend(build_stocky_torso_tank_and_shirt(bone_pos, mats))
    parts.extend(build_flared_jeans_belt_and_spurred_boots(bone_pos, mats))

    total_verts = 0
    total_tris = 0
    for obj, region in parts:
        skin_object_to_armature(obj, arm, bone_segs, region)
        total_verts += len(obj.data.vertices)
        total_tris += sum(max(1, len(p.vertices) - 2) for p in obj.data.polygons)

    previews = render_studio_previews(PREVIEW_DIR)

    # Also render a posed skinning QA shot (arms relaxed + stride + head turn), then restore Rest Pose before export!
    bpy.context.view_layer.objects.active = arm
    arm.select_set(True)
    bpy.ops.object.mode_set(mode="POSE")
    pose_tweaks = {
        "upperarm_l": (0.0, 0.0, 0.35),
        "upperarm_r": (0.0, 0.0, -0.35),
        "lowerarm_l": (0.0, -0.45, 0.0),
        "lowerarm_r": (0.0, 0.35, 0.0),
        "thigh_l": (0.0, 0.22, 0.0),
        "calf_l": (0.0, -0.25, 0.0),
        "thigh_r": (0.0, -0.18, 0.0),
        "head": (0.0, 0.0, 0.25),
    }
    for bname, rot_xyz in pose_tweaks.items():
        if bname in arm.pose.bones:
            pb = arm.pose.bones[bname]
            pb.rotation_mode = "XYZ"
            pb.rotation_euler = Euler(rot_xyz, "XYZ")
    bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode="OBJECT")

    # Quick single 3/4 posed render
    scene = bpy.context.scene
    bm_fl2 = bmesh.new()
    bmesh.ops.create_grid(bm_fl2, x_segments=4, y_segments=4, size=6.0)
    fl2 = finalize_mesh_object("_PoseFloor", bm_fl2, build_pbr_material("_PoseFloorMat", None, (0.13, 0.13, 0.14, 1.0), 0.0, 0.88), 0)
    ldata = bpy.data.lights.new("_PoseKey", type="AREA")
    ldata.energy = 260.0
    ldata.size = 1.8
    lobj = bpy.data.objects.new("_PoseKey", ldata)
    bpy.context.collection.objects.link(lobj)
    lobj.location = Vector((-1.9, -2.5, 2.4))
    lobj.rotation_euler = (Vector((0.0, 0.0, 1.05)) - lobj.location).to_track_quat("-Z", "Y").to_euler()
    cdata = bpy.data.cameras.new("_PoseCam")
    cdata.lens = 60.0
    cobj = bpy.data.objects.new("_PoseCam", cdata)
    bpy.context.collection.objects.link(cobj)
    cobj.location = Vector((-2.05, -2.60, 1.15))
    cobj.rotation_euler = (Vector((0.0, 0.02, 0.96)) - cobj.location).to_track_quat("-Z", "Y").to_euler()
    scene.camera = cobj
    pose_preview = PREVIEW_DIR / "07_posed_skinning_check.png"
    scene.render.filepath = str(pose_preview)
    bpy.ops.render.render(write_still=True)
    previews.append(pose_preview)
    for tmp in (fl2, lobj, cobj):
        bpy.data.objects.remove(tmp, do_unlink=True)

    # Restore clean A-pose rest pose before saving .blend and exporting UE5 .fbx
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode="POSE")
    for pb in arm.pose.bones:
        pb.rotation_euler = Euler((0.0, 0.0, 0.0), "XYZ")
        pb.rotation_quaternion = (1.0, 0.0, 0.0, 0.0)
        pb.location = Vector((0.0, 0.0, 0.0))
    bpy.ops.object.mode_set(mode="OBJECT")
    bpy.context.view_layer.update()

    blend_path = OUT_DIR / "SK_MontanaCowboy.blend"
    fbx_path = OUT_DIR / "SK_MontanaCowboy.fbx"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    for obj, _ in parts:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = arm

    bpy.ops.export_scene.fbx(
        filepath=str(fbx_path),
        use_selection=True,
        object_types={"ARMATURE", "MESH"},
        add_leaf_bones=False,
        bake_anim=False,
        mesh_smooth_type="FACE",
        use_mesh_modifiers=False,
        path_mode="COPY",
        embed_textures=True,
    )

    print(f"COWBOY_BUILD_OK verts={total_verts} tris={total_tris} parts={len(parts)}")
    print(f"BLEND={blend_path}")
    print(f"FBX={fbx_path}")
    for p in previews:
        print(f"PREVIEW={p}")


if __name__ == "__main__":
    main()
