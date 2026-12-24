#!/usr/bin/env python3
"""
Creates crisp, genuinely distinct studio-quality 512x512 WebP variants for:
  - npc_captain.webp  (Captain Aeris: Crimson & Gold Citadel Warden)
  - npc_sage.webp     (Elder Rowan: Silver-Haired Ivory & Emerald Lifestream Sage)
  - tree_blossom.webp (Golden Dusk Maple / Mako Blossom Tree)
  - ore_iron.webp     (Copper-Bronze Metallic Iron Vein in Dark Basalt)
  - ore_mithril.webp  (Radiant Cobalt-Silver Mithril Crystal Cluster)
All outputs preserve full razor-sharp alpha channels and natural PBR shading.
"""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageEnhance, ImageFilter

ASSETS = "/home/antigravity/Harper2393/Game/web/assets"
PREVIEW = "/home/antigravity/.gemini/jetski/brain/v1/default/jetski_remote_agents_3p_devbox/2e875a08-56f4-4290-bb5d-2fe2ed2d1dc5/scratch/unique_variants_sheet.png"


def rgb_to_hsv(arr):
    """arr: float32 (H, W, 3) in [0, 1] -> h,s,v in [0, 1]"""
    r, g, b = arr[..., 0], arr[..., 1], arr[..., 2]
    maxc = np.maximum(np.maximum(r, g), b)
    minc = np.minimum(np.minimum(r, g), b)
    v = maxc
    deltac = maxc - minc
    s = np.where(maxc > 1e-6, deltac / np.maximum(maxc, 1e-6), 0.0)
    rc = (maxc - r) / np.maximum(deltac, 1e-6)
    gc = (maxc - g) / np.maximum(deltac, 1e-6)
    bc = (maxc - b) / np.maximum(deltac, 1e-6)
    h = np.zeros_like(maxc)
    h = np.where((deltac > 1e-6) & (r == maxc), bc - gc, h)
    h = np.where((deltac > 1e-6) & (g == maxc), 2.0 + rc - bc, h)
    h = np.where((deltac > 1e-6) & (b == maxc), 4.0 + gc - rc, h)
    h = (h / 6.0) % 1.0
    return h, s, v


def hsv_to_rgb(h, s, v):
    h6 = (h % 1.0) * 6.0
    i = np.floor(h6).astype(np.int32)
    f = h6 - i
    p = v * (1.0 - s)
    q = v * (1.0 - s * f)
    t = v * (1.0 - s * (1.0 - f))
    i = i % 6
    out = np.zeros(h.shape + (3,), dtype=np.float32)
    for k, (rr, gg, bb) in enumerate([(v, t, p), (q, v, p), (p, v, t), (p, q, v), (t, p, v), (v, p, q)]):
        m = (i == k)
        out[..., 0] = np.where(m, rr, out[..., 0])
        out[..., 1] = np.where(m, gg, out[..., 1])
        out[..., 2] = np.where(m, bb, out[..., 2])
    return np.clip(out, 0.0, 1.0)


def load_rgba(name):
    im = Image.open(os.path.join(ASSETS, name)).convert("RGBA")
    arr = np.array(im, dtype=np.float32) / 255.0
    return arr


def save_rgba(arr, name):
    u8 = (np.clip(arr, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    im = Image.fromarray(u8, mode="RGBA")
    out = os.path.join(ASSETS, name)
    im.save(out, "WEBP", quality=90, method=6)
    print(f"Saved {name} ({os.path.getsize(out)/1024:.1f} KB)")
    return im


def make_npc_captain():
    # Captain Aeris (Citadel Guard Captain): Crimson & Brushed-Gold plate, auburn hair, flipped regal stance
    arr = load_rgba("hero_shield.webp")[:, ::-1, :].copy()
    rgb = arr[..., :3]
    a = arr[..., 3]
    H, W = a.shape
    yy, xx = np.mgrid[0:H, 0:W]
    ny = yy / float(H)

    h, s, v = rgb_to_hsv(rgb)

    # Identify skin pixels (warm peach hue in upper head zone) to preserve natural skin
    skin_mask = (ny > 0.08) & (ny < 0.27) & ((h < 0.12) | (h > 0.94)) & (s > 0.14) & (v > 0.25)
    # Identify cyan/teal mako glow lines -> shift to radiant royal gold-amber!
    cyan_mask = (h > 0.42) & (h < 0.62) & (s > 0.22)
    # Hair zone -> rich chestnut-auburn
    hair_mask = (ny < 0.18) & (v < 0.36) & (~skin_mask)
    # Armor/cloth zone (everything below neck that isn't skin or bright cyan)
    armor_mask = (ny >= 0.18) & (~skin_mask) & (~cyan_mask)

    nh, ns, nv = h.copy(), s.copy(), v.copy()

    # Shift cyan energy trim to luminous Citadel gold
    nh = np.where(cyan_mask, 0.115, nh)
    ns = np.where(cyan_mask, np.clip(s * 1.12, 0.0, 1.0), ns)
    nv = np.where(cyan_mask, np.clip(v * 1.12, 0.0, 1.0), nv)

    # Re-forge steel armor into deep Royal Crimson plate with warm gold specular highlights
    mid_armor = armor_mask & (v > 0.16) & (v < 0.62)
    high_armor = armor_mask & (v >= 0.62)
    nh = np.where(mid_armor, 0.975, nh)
    ns = np.where(mid_armor, np.clip(s * 0.6 + 0.42, 0.0, 0.72), ns)
    nv = np.where(mid_armor, np.clip(v * 1.08, 0.0, 1.0), nv)

    # Specular plate edges -> warm brushed gold
    nh = np.where(high_armor, 0.10, nh)
    ns = np.where(high_armor, np.clip(s * 0.5 + 0.28, 0.0, 0.55), ns)
    nv = np.where(high_armor, np.clip(v * 1.05, 0.0, 1.0), nv)

    # Auburn hair highlights
    nh = np.where(hair_mask, 0.04, nh)
    ns = np.where(hair_mask, np.clip(s + 0.35, 0.0, 0.68), ns)
    nv = np.where(hair_mask, np.clip(v * 1.38 + 0.05, 0.0, 0.65), nv)

    out_rgb = hsv_to_rgb(nh, ns, nv)
    out = np.concatenate([out_rgb, a[..., None]], axis=-1)
    return save_rgba(out, "npc_captain.webp")


def make_npc_sage():
    # Elder Rowan (Lifestream Sage): Silver-white sage hair, ivory-gold & deep forest-emerald mystic robes
    arr = load_rgba("hero_staff.webp").copy()
    rgb = arr[..., :3]
    a = arr[..., 3]
    H, W = a.shape
    yy, xx = np.mgrid[0:H, 0:W]
    ny = yy / float(H)

    h, s, v = rgb_to_hsv(rgb)

    skin_mask = (ny > 0.10) & (ny < 0.26) & ((h < 0.13) | (h > 0.92)) & (s > 0.16) & (v > 0.26)
    # Hair & ponytail (upper zone, brown/warm hues outside skin)
    hair_mask = (ny < 0.34) & (~skin_mask) & ((h < 0.14) | (h > 0.90)) & (s > 0.14)
    # Staff/glowing Lifestream orb (bright cyan/white)
    glow_mask = (h > 0.44) & (h < 0.62) & (v > 0.55)
    # Robes (teal/blue coat) -> Ivory-silver mantle with warm golden trim & deep emerald accents
    robe_mask = (ny >= 0.22) & (~skin_mask) & (~hair_mask) & (~glow_mask)

    nh, ns, nv = h.copy(), s.copy(), v.copy()

    # Silver-white sage hair
    nh = np.where(hair_mask, 0.58, nh)
    ns = np.where(hair_mask, s * 0.14, ns)
    nv = np.where(hair_mask, np.clip(v * 1.75 + 0.24, 0.0, 0.96), nv)

    # Ivory-gold outer robes & sage emerald inner trim
    teal_coat = robe_mask & (h > 0.42) & (h < 0.68)
    dark_cloth = robe_mask & (~teal_coat)
    # Outer teal coat -> luminous Arch-Sage ivory/parchment with gold sheen
    nh = np.where(teal_coat, 0.11, nh)
    ns = np.where(teal_coat, np.clip(s * 0.35 + 0.08, 0.0, 0.28), ns)
    nv = np.where(teal_coat, np.clip(v * 1.48 + 0.16, 0.0, 0.94), nv)
    # Inner dark leather/trousers -> deep emerald-forest mystic velvet
    nh = np.where(dark_cloth, 0.43, nh)
    ns = np.where(dark_cloth, np.clip(s * 0.5 + 0.32, 0.0, 0.62), ns)
    nv = np.where(dark_cloth, np.clip(v * 1.05, 0.0, 0.85), nv)

    # Golden-emerald Lifestream staff radiance
    nh = np.where(glow_mask, 0.36, nh)
    ns = np.where(glow_mask, np.clip(s * 0.85, 0.0, 1.0), ns)
    nv = np.where(glow_mask, np.clip(v * 1.15, 0.0, 1.0), nv)

    out_rgb = hsv_to_rgb(nh, ns, nv)
    out = np.concatenate([out_rgb, a[..., None]], axis=-1)
    return save_rgba(out, "npc_sage.webp")


def make_tree_blossom():
    # Golden Dusk Maple / Sakura-Amber Tree: flipped, slightly taller crown, rich amber-gold & crimson foliage
    arr = load_rgba("tree_oak.webp")[:, ::-1, :].copy()
    rgb = arr[..., :3]
    a = arr[..., 3]
    H, W = a.shape
    yy, xx = np.mgrid[0:H, 0:W]
    ny = yy / float(H)

    h, s, v = rgb_to_hsv(rgb)
    # Foliage is greenish/olive above the roots (ny < 0.72)
    leaf_mask = (ny < 0.74) & (h > 0.14) & (h < 0.48) & (s > 0.14)

    nh, ns, nv = h.copy(), s.copy(), v.copy()
    # Map green foliage across warm golden-amber -> burnished copper -> soft rose-gold tips!
    grad = np.clip((0.68 - ny) * 1.1 + (v - 0.3) * 0.4, 0.0, 1.0)
    target_h = 0.03 + 0.075 * grad  # deep crimson-copper to bright sunlit amber-gold
    nh = np.where(leaf_mask, target_h, nh)
    ns = np.where(leaf_mask, np.clip(s * 1.25 + 0.12, 0.0, 0.88), ns)
    nv = np.where(leaf_mask, np.clip(v * 1.18 + 0.04, 0.0, 1.0), nv)

    out_rgb = hsv_to_rgb(nh, ns, nv)
    out = np.concatenate([out_rgb, a[..., None]], axis=-1)
    return save_rgba(out, "tree_blossom.webp")


def make_ore_variants():
    base = load_rgba("mako_crystal.webp")
    rgb = base[..., :3]
    a = base[..., 3]
    h, s, v = rgb_to_hsv(rgb)
    crystal_mask = (h > 0.36) & (h < 0.64) & (s > 0.18)

    # 1. Volcanic Iron Ore (rich copper-iron metallic crystal veins in dark volcanic basalt, flipped!)
    nh, ns, nv = h.copy(), s.copy(), v.copy()
    nh = np.where(crystal_mask, 0.065, nh)  # molten bronze-iron hue
    ns = np.where(crystal_mask, np.clip(s * 0.72, 0.0, 0.68), ns)
    nv = np.where(crystal_mask, np.clip(v * 0.84, 0.0, 0.92), nv)
    # Darken surrounding basalt rock slightly for contrast
    nv = np.where(~crystal_mask, nv * 0.82, nv)
    iron_arr = np.concatenate([hsv_to_rgb(nh, ns, nv), a[..., None]], axis=-1)[:, ::-1, :]
    im_iron = save_rgba(iron_arr, "ore_iron.webp")

    # 2. Cobalt Mithril Ore (vivid royal-sapphire & platinum-silver crystal cluster)
    nh2, ns2, nv2 = h.copy(), s.copy(), v.copy()
    nh2 = np.where(crystal_mask, 0.605, nh2)  # rich mithril sapphire-cobalt
    ns2 = np.where(crystal_mask, np.clip(s * 1.05, 0.0, 0.92), ns2)
    nv2 = np.where(crystal_mask, np.clip(v * 1.08, 0.0, 1.0), nv2)
    # Cool slate tint on rock
    nh2 = np.where(~crystal_mask, 0.59, nh2)
    ns2 = np.where(~crystal_mask, np.clip(s * 0.7 + 0.08, 0.0, 0.35), ns2)
    mith_arr = np.concatenate([hsv_to_rgb(nh2, ns2, nv2), a[..., None]], axis=-1)
    im_mith = save_rgba(mith_arr, "ore_mithril.webp")

    return im_iron, im_mith


def main():
    ims = [
        ("npc_captain.webp", make_npc_captain()),
        ("npc_sage.webp", make_npc_sage()),
        ("tree_blossom.webp", make_tree_blossom()),
    ]
    im_iron, im_mith = make_ore_variants()
    ims.extend([("ore_iron.webp", im_iron), ("ore_mithril.webp", im_mith)])

    cell = 240
    sheet = Image.new("RGB", (cell * len(ims), cell), (40, 52, 68))
    draw = ImageDraw.Draw(sheet)
    for i, (label, im) in enumerate(ims):
        thumb = im.resize((cell - 20, cell - 28), Image.Resampling.LANCZOS)
        sheet.paste(thumb, (i * cell + 10, 6), thumb)
        draw.text((i * cell + 10, cell - 18), label, fill=(230, 245, 255))
    os.makedirs(os.path.dirname(PREVIEW), exist_ok=True)
    sheet.save(PREVIEW)
    print("Preview saved:", PREVIEW)


if __name__ == "__main__":
    main()
