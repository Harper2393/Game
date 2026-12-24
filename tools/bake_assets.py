#!/usr/bin/env python3
"""
Chroma-key & despill pipeline for Mako Realm FF7 Remake art assets.
Converts magenta-keyed renders into clean, zero-fringe, bottom-anchored RGBA PNGs in web/assets/.
"""
import glob
import os
import numpy as np
from PIL import Image, ImageFilter

ART_DIR = "/home/antigravity/.gemini/jetski/brain/v1/default/jetski_remote_agents_3p_devbox/2e875a08-56f4-4290-bb5d-2fe2ed2d1dc5"
OUT_DIR = "/home/antigravity/Harper2393/Game/web/assets"

ASSET_MAP = {
    "hero_buster":    ("hero_buster_sprite_*.jpg",    512),
    "hero_katana":    ("hero_katana_sprite_*.jpg",    512),
    "hero_shield":    ("hero_shield_sprite_*.jpg",    512),
    "hero_staff":     ("hero_staff_sprite_*.jpg",     512),
    "enemy_scrapper": ("enemy_scrapper_sprite_*.jpg", 512),
    "enemy_hound":    ("enemy_hound_sprite_*.jpg",    512),
    "enemy_sentinel": ("enemy_sentinel_sprite_*.jpg", 512),
    "enemy_golem":    ("enemy_golem_sprite_*.jpg",    512),
    "npc_warden":     ("npc_warden_sprite_*.jpg",     512),
    "tree_oak":       ("tree_oak_sprite_*.jpg",       512),
    "tree_willow":    ("tree_willow_sprite_*.jpg",    512),
    "mako_crystal":   ("mako_crystal_sprite_*.jpg",   512),
    "mako_spire":     ("mako_spire_sprite_*.jpg",     512),
}

def chroma_key_magenta(img: Image.Image) -> Image.Image:
    arr = np.asarray(img.convert("RGB"), dtype=np.float32) / 255.0
    r, g, b = arr[:, :, 0], arr[:, :, 1], arr[:, :, 2]

    # Magenta excess: strong R and B with low G (red armor has low B so it stays safe!)
    rb_min = np.minimum(r, b)
    mag_excess = rb_min - g
    rb_diff = np.abs(r - b)

    # Pure background has high mag_excess (> 0.25) and R ~ B
    # Smooth matte transition between 0.14 and 0.36
    is_mag_hue = (rb_diff < 0.38) & (r > 0.32) & (b > 0.32)
    matte = np.clip((mag_excess - 0.12) / 0.24, 0.0, 1.0)
    matte = np.where(is_mag_hue, matte, 0.0)
    alpha = 1.0 - matte

    # Remove tiny leftover faint magenta mist far from subject
    alpha = np.where(alpha < 0.08, 0.0, alpha)

    # Spill suppression: eliminate pink fringe on anti-aliased edges (hair, willow leaves, glowing crystals)
    spill = np.clip(rb_min - g, 0.0, 1.0)
    edge_mask = (alpha > 0.0) & ((alpha < 0.99) | ((mag_excess > 0.08) & (rb_diff < 0.30)))
    # Replace magenta cast by pulling R and B down proportionally to excess
    despill_amt = np.where(edge_mask, spill * 0.92, 0.0)
    r_clean = np.clip(r - despill_amt * 0.85, 0.0, 1.0)
    b_clean = np.clip(b - despill_amt * 0.85, 0.0, 1.0)
    # Slightly lift G on desaturated glowing/white hair edges so hair stays bright silver/gold
    g_clean = np.clip(g + despill_amt * 0.22, 0.0, 1.0)

    rgba = np.zeros((arr.shape[0], arr.shape[1], 4), dtype=np.uint8)
    rgba[:, :, 0] = (r_clean * 255.0).astype(np.uint8)
    rgba[:, :, 1] = (g_clean * 255.0).astype(np.uint8)
    rgba[:, :, 2] = (b_clean * 255.0).astype(np.uint8)
    rgba[:, :, 3] = (alpha * 255.0).astype(np.uint8)
    return Image.fromarray(rgba, mode="RGBA")

def trim_and_anchor_bottom(rgba: Image.Image, target_size: int) -> Image.Image:
    # Find tight bounding box of opaque pixels (alpha > 24)
    a = np.asarray(rgba)[:, :, 3]
    ys, xs = np.where(a > 24)
    if len(xs) == 0 or len(ys) == 0:
        return rgba.resize((target_size, target_size), Image.LANCZOS)

    x0, x1 = int(xs.min()), int(xs.max()) + 1
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    crop = rgba.crop((x0, y0, x1, y1))

    # Scale to fit comfortably inside target_size with 4% top/side margin, feet flush near bottom (2% margin)
    cw, ch = crop.size
    max_w = int(target_size * 0.94)
    max_h = int(target_size * 0.95)
    scale = min(max_w / max(1, cw), max_h / max(1, ch))
    nw = max(1, int(round(cw * scale)))
    nh = max(1, int(round(ch * scale)))
    resized = crop.resize((nw, nh), Image.LANCZOS)

    out = Image.new("RGBA", (target_size, target_size), (0, 0, 0, 0))
    px = (target_size - nw) // 2
    py = target_size - nh - int(target_size * 0.015)
    out.paste(resized, (px, py), resized)
    return out

def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    for key, (pattern, sz) in ASSET_MAP.items():
        matches = sorted(glob.glob(os.path.join(ART_DIR, pattern)))
        if not matches:
            print(f"[WARN] Missing source for {key}: {pattern}")
            continue
        src = matches[-1]
        img = Image.open(src)
        cut = chroma_key_magenta(img)
        final = trim_and_anchor_bottom(cut, sz)
        out_path = os.path.join(OUT_DIR, f"{key}.webp")
        final.save(out_path, format="WEBP", quality=92, method=5)
        kb = os.path.getsize(out_path) / 1024.0
        print(f"[OK] {key}.webp ({sz}x{sz}, {kb:.1f} KB)")

    # Generate a verification contact sheet on dark Midgar twilight background to visually inspect cutouts!
    sheet = Image.new("RGB", (512 * 4, 512 * 2), (16, 28, 44))
    preview_keys = ["hero_buster", "hero_katana", "hero_shield", "hero_staff",
                    "enemy_golem", "enemy_hound", "tree_oak", "mako_spire"]
    for idx, k in enumerate(preview_keys):
        p = os.path.join(OUT_DIR, f"{k}.png")
        if os.path.exists(p):
            im = Image.open(p)
            sheet.paste(im, ((idx % 4) * 512, (idx // 4) * 512), im)
    sheet_path = os.path.join(ART_DIR, "cutout_preview_sheet.jpg")
    sheet.resize((1024, 512), Image.LANCZOS).save(sheet_path, quality=90)
    print(f"[OK] Preview sheet saved: {sheet_path}")

if __name__ == "__main__":
    main()
