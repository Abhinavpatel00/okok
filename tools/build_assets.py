#!/usr/bin/env python3
"""
Handcrafted SVG -> premultiplied RGBA atlas + cold-press paper + botanical ink marks + NotoSerif font atlas.
All illustrations follow Dawnlings' Art Bible: #241638 plum-ink keylines, asymmetric organic curves,
restrained watercolor gradients, and zero speckled noise.
"""
import json
import math
import os
import random
import subprocess
import tempfile
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "art")
os.makedirs(OUT_DIR, exist_ok=True)

INK = "#241638"

def svg_to_pil(svg_body: str, w: int, h: int, scale: int = 2) -> Image.Image:
    svg = (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w*scale}" height="{h*scale}" '
        f'viewBox="0 0 {w} {h}">{svg_body}</svg>'
    )
    with tempfile.NamedTemporaryFile("w", suffix=".svg", delete=False) as tf:
        tf.write(svg)
        svg_path = tf.name
    png_path = svg_path + ".png"
    try:
        subprocess.run(
            ["rsvg-convert", "-w", str(w * scale), "-h", str(h * scale), svg_path, "-o", png_path],
            check=True,
        )
        im = Image.open(png_path).convert("RGBA")
        if scale > 1:
            im = im.resize((w, h), Image.Resampling.LANCZOS)
        return im
    finally:
        if os.path.exists(svg_path):
            os.remove(svg_path)
        if os.path.exists(png_path):
            os.remove(png_path)


def defs_grad(gid: str, x1: str, y1: str, x2: str, y2: str, stops):
    s = "".join(f'<stop offset="{o}" stop-color="{c}" stop-opacity="{a}"/>' for o, c, a in stops)
    return f'<linearGradient id="{gid}" x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}">{s}</linearGradient>'


def defs_rad(gid: str, cx: str, cy: str, r: str, stops):
    s = "".join(f'<stop offset="{o}" stop-color="{c}" stop-opacity="{a}"/>' for o, c, a in stops)
    return f'<radialGradient id="{gid}" cx="{cx}" cy="{cy}" r="{r}">{s}</radialGradient>'


def build_sprites():
    sprites = {}

    # 1. fern_tall (84x156)
    sprites["fern_tall"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("g", "0%", "100%", "10%", "0%", [(0, "#1F7A70", 1), (0.55, "#46A888", 1), (1, "#9EE07E", 1)])}</defs>
            <path d="M40 150 C38 110, 42 58, 54 12" fill="none" stroke="{INK}" stroke-width="4" stroke-linecap="round"/>
            <path d="M40 132 C24 124, 15 112, 14 104 C25 108, 35 118, 40 124 Z" fill="url(#g)" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M41 124 C56 116, 68 106, 70 96 C58 102, 48 112, 41 118 Z" fill="url(#g)" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M41 105 C24 96, 13 84, 12 75 C25 81, 35 90, 41 97 Z" fill="url(#g)" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M42 97 C58 88, 70 76, 72 67 C58 74, 49 83, 42 90 Z" fill="url(#g)" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M43 76 C28 67, 19 56, 19 47 C31 54, 39 63, 44 69 Z" fill="url(#g)" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M45 68 C58 58, 68 48, 69 39 C58 46, 50 55, 45 61 Z" fill="url(#g)" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M47 47 C36 38, 30 28, 32 20 C40 27, 45 35, 48 41 Z" fill="url(#g)" stroke="{INK}" stroke-width="2.1" stroke-linejoin="round"/>
            <path d="M49 38 C59 30, 64 21, 61 13 C55 19, 51 27, 49 33 Z" fill="url(#g)" stroke="{INK}" stroke-width="2.1" stroke-linejoin="round"/>
            <path d="M51 20 C50 11, 53 6, 57 7 C57 12, 55 18, 52 22 Z" fill="#B6EB84" stroke="{INK}" stroke-width="2"/>
            """,
            84, 156,
        ),
        0.50, 0.96,
    )

    # 2. fern_curl (64x108)
    sprites["fern_curl"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("g", "0%", "100%", "0%", "0%", [(0, "#238075", 1), (0.65, "#67C98F", 1), (1, "#C3EA74", 1)])}</defs>
            <path d="M32 102 C30 74, 24 46, 33 26 C40 12, 53 16, 51 29 C49 39, 39 40, 38 31" fill="none" stroke="{INK}" stroke-width="9" stroke-linecap="round"/>
            <path d="M32 102 C30 74, 24 46, 33 26 C40 12, 53 16, 51 29 C49 39, 39 40, 38 31" fill="none" stroke="url(#g)" stroke-width="5.2" stroke-linecap="round"/>
            <path d="M29 76 C17 70, 11 61, 13 54 C21 58, 27 65, 30 71 Z" fill="#6BCB91" stroke="{INK}" stroke-width="2"/>
            <path d="M31 58 C42 52, 49 46, 50 40 C42 44, 36 49, 31 54 Z" fill="#8CD98A" stroke="{INK}" stroke-width="2"/>
            """,
            64, 108,
        ),
        0.50, 0.95,
    )

    # 3. reed (58x140)
    sprites["reed"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("g", "0%", "100%", "0%", "0%", [(0, "#24736E", 1), (1, "#7BD18B", 1)])}</defs>
            <path d="M28 134 C25 96, 20 56, 12 16 C18 46, 26 86, 31 134 Z" fill="url(#g)" stroke="{INK}" stroke-width="2"/>
            <path d="M30 134 C33 94, 41 56, 48 22 C43 56, 36 94, 33 134 Z" fill="url(#g)" stroke="{INK}" stroke-width="2"/>
            <path d="M29 134 L30 22" stroke="{INK}" stroke-width="3.2" stroke-linecap="round"/>
            <rect x="24.5" y="22" width="11" height="34" rx="5.5" fill="#7D495C" stroke="{INK}" stroke-width="2.2"/>
            <path d="M28 27 L28 49" stroke="#B57587" stroke-width="1.8" stroke-linecap="round" opacity="0.65"/>
            """,
            58, 140,
        ),
        0.50, 0.96,
    )

    # 4. moss_tuft (54x46)
    sprites["moss_tuft"] = (
        svg_to_pil(
            f"""<path d="M26 42 C20 30, 12 20, 9 13 C16 17, 23 27, 27 38 Z" fill="#67C78C" stroke="{INK}" stroke-width="2"/>
            <path d="M27 42 C25 27, 26 14, 29 6 C31 15, 31 28, 29 42 Z" fill="#9EE27B" stroke="{INK}" stroke-width="2"/>
            <path d="M29 42 C34 31, 41 22, 46 16 C42 25, 36 33, 31 42 Z" fill="#46A986" stroke="{INK}" stroke-width="2"/>
            """,
            54, 46,
        ),
        0.50, 0.92,
    )

    # 5. hanging_vine (64x144)
    sprites["hanging_vine"] = (
        svg_to_pil(
            f"""<path d="M32 4 C34 40, 26 84, 34 134" fill="none" stroke="{INK}" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M32 32 C18 32, 11 40, 14 48 C22 47, 29 40, 32 34 Z" fill="#5EC58D" stroke="{INK}" stroke-width="2"/>
            <path d="M30 58 C44 58, 52 66, 48 75 C40 73, 33 66, 30 60 Z" fill="#82D98D" stroke="{INK}" stroke-width="2"/>
            <path d="M30 86 C17 88, 12 96, 16 104 C24 101, 29 94, 31 88 Z" fill="#45A989" stroke="{INK}" stroke-width="2"/>
            <path d="M33 114 C44 116, 49 124, 45 131 C38 128, 34 121, 33 114 Z" fill="#9EE27E" stroke="{INK}" stroke-width="2"/>
            <circle cx="34" cy="135" r="4.5" fill="#FFE280" stroke="{INK}" stroke-width="1.8"/>
            """,
            64, 144,
        ),
        0.50, 0.04,
    )

    # 6. fg_fern (160x220) — Hollow Knight dark framing silhouette
    sprites["fg_fern"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("fg", "0%", "100%", "0%", "0%", [(0, "#100820", 0.96), (1, "#22133B", 0.90)])}</defs>
            <path d="M78 214 C72 152, 76 80, 96 14" fill="none" stroke="#160C2A" stroke-width="7" stroke-linecap="round"/>
            <path d="M76 184 C44 172, 22 152, 18 136 C40 144, 60 160, 76 172 Z" fill="url(#fg)"/>
            <path d="M77 170 C108 156, 134 136, 142 118 C118 128, 96 146, 77 158 Z" fill="url(#fg)"/>
            <path d="M76 138 C42 124, 20 102, 16 86 C42 96, 62 112, 77 126 Z" fill="url(#fg)"/>
            <path d="M79 124 C112 108, 136 86, 144 68 C118 80, 98 96, 79 112 Z" fill="url(#fg)"/>
            <path d="M81 92 C52 78, 34 58, 34 42 C56 54, 70 68, 82 82 Z" fill="url(#fg)"/>
            <path d="M85 76 C110 62, 128 42, 132 26 C112 38, 96 54, 85 66 Z" fill="url(#fg)"/>
            <path d="M90 44 C72 30, 64 16, 68 4 C80 14, 87 26, 92 38 Z" fill="url(#fg)"/>
            """,
            160, 220,
        ),
        0.50, 0.97,
    )

    # 7. kelp (72x168)
    sprites["kelp"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("k", "0%", "100%", "0%", "0%", [(0, "#1E6F7D", 1), (0.6, "#3FB6A8", 1), (1, "#9EEBE0", 1)])}</defs>
            <path d="M36 162 C24 128, 48 96, 30 62 C18 40, 38 18, 42 8 C46 28, 32 48, 44 74 C56 100, 34 132, 38 162 Z"
                  fill="url(#k)" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>
            <circle cx="25" cy="96" r="5" fill="#7DE5D6" stroke="{INK}" stroke-width="2"/>
            <circle cx="47" cy="54" r="4.5" fill="#A9F5E8" stroke="{INK}" stroke-width="2"/>
            """,
            72, 168,
        ),
        0.50, 0.96,
    )

    # 8. coral_branch (96x108)
    sprites["coral_branch"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("cb", "0%", "100%", "0%", "0%", [(0, "#D65A68", 1), (1, "#FFA49A", 1)])}</defs>
            <path d="M44 102 C44 82, 44 68, 32 54 C22 42, 14 34, 18 24 C22 17, 30 22, 34 34 C38 42, 42 46, 44 48
                     C42 32, 42 14, 50 10 C58 8, 60 20, 56 38 C54 46, 54 54, 56 58
                     C64 46, 74 32, 82 36 C88 40, 82 54, 70 66 C60 76, 56 86, 56 102 Z"
                  fill="url(#cb)" stroke="{INK}" stroke-width="2.6" stroke-linejoin="round"/>
            <circle cx="48" cy="70" r="2.2" fill="#FFF3E0" opacity="0.65"/>
            <circle cx="52" cy="82" r="2" fill="#FFF3E0" opacity="0.65"/>
            <circle cx="28" cy="36" r="1.8" fill="#FFF3E0" opacity="0.65"/>
            """,
            96, 108,
        ),
        0.50, 0.95,
    )

    # 9. pine_snow (128x188)
    sprites["pine_snow"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("p", "0%", "100%", "0%", "0%", [(0, "#243568", 1), (1, "#4568A6", 1)])}</defs>
            <rect x="57" y="144" width="14" height="36" rx="4" fill="#5A405C" stroke="{INK}" stroke-width="2.6"/>
            <path d="M64 12 L106 72 C92 78, 78 79, 64 78 C50 79, 36 78, 22 72 Z" fill="url(#p)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M64 12 L88 47 C78 52, 72 44, 64 48 C56 44, 50 52, 40 47 Z" fill="#F2F7FF" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M64 50 L114 116 C96 122, 80 124, 64 122 C48 124, 32 122, 14 116 Z" fill="url(#p)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M64 50 L94 90 C84 95, 76 86, 64 91 C52 86, 44 95, 34 90 Z" fill="#F2F7FF" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M64 88 L120 156 C100 162, 82 164, 64 162 C46 164, 28 162, 8 156 Z" fill="url(#p)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M64 88 L98 130 C84 136, 76 126, 64 132 C52 126, 44 136, 30 130 Z" fill="#F2F7FF" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            """,
            128, 188,
        ),
        0.50, 0.96,
    )

    # 10. pine_dark (120x188) — mid/foreground dark conifer silhouette
    sprites["pine_dark"] = (
        svg_to_pil(
            f"""<path d="M54 182 L54 148 L12 152 L48 106 L20 108 L50 66 L28 68 L60 12 L92 68 L70 66 L100 108 L72 106 L108 152 L66 148 L66 182 Z"
                  fill="#181232" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>""",
            120, 188,
        ),
        0.50, 0.97,
    )

    # 11. sunseed (72x72) — glowing golden winged seed
    sprites["sunseed"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("sg", "50%", "50%", "50%", [(0, "#FFF6C4", 0.9), (0.55, "#FFC444", 0.35), (1, "#FF9B38", 0)])}
            {defs_grad("sb", "0%", "0%", "0%", "100%", [(0, "#FFF3B0", 1), (0.6, "#FFBF3A", 1), (1, "#F07A3A", 1)])}</defs>
            <circle cx="36" cy="36" r="32" fill="url(#sg)"/>
            <path d="M36 30 C24 14, 10 12, 8 22 C7 30, 18 36, 32 37 Z" fill="#FFE79A" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M36 30 C48 14, 62 12, 64 22 C65 30, 54 36, 40 37 Z" fill="#FFE79A" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
            <path d="M36 22 C44 26, 47 38, 43 48 C40 54, 36 58, 36 58 C36 58, 32 54, 29 48 C25 38, 28 26, 36 22 Z"
                  fill="url(#sb)" stroke="{INK}" stroke-width="2.6" stroke-linejoin="round"/>
            <ellipse cx="34" cy="34" rx="3.2" ry="6" fill="#FFFDF0" opacity="0.85"/>
            """,
            72, 72,
        ),
        0.50, 0.55,
    )

    # 12. glimmer (48x48) — delicate 4-point dew-mote
    sprites["glimmer"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("gl", "50%", "50%", "50%", [(0, "#FFFFFF", 0.95), (0.45, "#74F2E6", 0.45), (1, "#5CC8E0", 0)])}</defs>
            <circle cx="24" cy="24" r="21" fill="url(#gl)"/>
            <path d="M24 8 C26 19, 29 22, 40 24 C29 26, 26 29, 24 40 C22 29, 19 26, 8 24 C19 22, 22 19, 24 8 Z"
                  fill="#F8FFF8" stroke="{INK}" stroke-width="1.8" stroke-linejoin="round"/>
            """,
            48, 48,
        ),
        0.50, 0.50,
    )

    # 13. bouncecap (128x112) — coral forest toadstool trampoline
    sprites["bouncecap"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("cap", "0%", "0%", "0%", "100%", [(0, "#FF9A86", 1), (0.6, "#EB6A5B", 1), (1, "#B84356", 1)])}</defs>
            <path d="M52 104 C50 86, 52 68, 54 54 L74 54 C76 68, 78 86, 76 104 Z" fill="#F8E9CF" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <ellipse cx="64" cy="56" rx="46" ry="13" fill="#DFC3A6" stroke="{INK}" stroke-width="2.6"/>
            <path d="M14 54 C14 22, 38 10, 64 10 C90 10, 114 22, 114 54 C96 47, 32 47, 14 54 Z"
                  fill="url(#cap)" stroke="{INK}" stroke-width="3" stroke-linejoin="round"/>
            <ellipse cx="42" cy="30" rx="9" ry="6" transform="rotate(-14 42 30)" fill="#FFF2DA" opacity="0.9"/>
            <ellipse cx="78" cy="24" rx="7" ry="5" transform="rotate(12 78 24)" fill="#FFF2DA" opacity="0.9"/>
            <ellipse cx="94" cy="39" rx="6" ry="4" fill="#FFF2DA" opacity="0.85"/>
            <circle cx="28" cy="41" r="4.2" fill="#FFF2DA" opacity="0.85"/>
            """,
            128, 112,
        ),
        0.50, 0.93,
    )

    # 14. jelly (112x112) — translucent moon jellyfish bouncer
    sprites["jelly"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("jb", "50%", "35%", "60%", [(0, "#E6FBFF", 0.95), (0.6, "#8AC4F2", 0.85), (1, "#A67CE2", 0.88)])}</defs>
            <path d="M36 62 C32 78, 40 90, 34 104" fill="none" stroke="#B690EC" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M56 64 C58 80, 52 92, 58 106" fill="none" stroke="#8ADCF2" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M76 62 C80 78, 72 90, 78 104" fill="none" stroke="#B690EC" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M16 56 C16 24, 36 12, 56 12 C76 12, 96 24, 96 56 C84 62, 72 56, 64 60 C56 64, 48 56, 40 60 C32 64, 24 60, 16 56 Z"
                  fill="url(#jb)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M32 32 C38 22, 52 20, 62 24" fill="none" stroke="#FFFFFF" stroke-width="3" stroke-linecap="round" opacity="0.7"/>
            """,
            112, 112,
        ),
        0.50, 0.52,
    )

    # 15. prickle (80x80) — spiky bramble urchin
    pts = []
    for i in range(20):
        a = i * math.pi / 10.0
        r = 35.0 if i % 2 == 0 else 21.0
        pts.append(f"{40 + math.cos(a)*r:.1f},{40 + math.sin(a)*r:.1f}")
    sprites["prickle"] = (
        svg_to_pil(
            f"""<polygon points="{' '.join(pts)}" fill="#983A6E" stroke="{INK}" stroke-width="2.6" stroke-linejoin="round"/>
            <circle cx="40" cy="40" r="15" fill="#5D2452" stroke="{INK}" stroke-width="2.2"/>
            <circle cx="35" cy="36" r="3" fill="#FFA4BC"/>
            <circle cx="45" cy="36" r="3" fill="#FFA4BC"/>
            """,
            80, 80,
        ),
        0.50, 0.50,
    )

    # 16. tide_shell_closed & tide_shell_open (88x84)
    sprites["tide_shell_closed"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("ts", "0%", "0%", "100%", "100%", [(0, "#F6E2C4", 1), (1, "#B884A6", 1)])}</defs>
            <path d="M14 68 C10 38, 28 14, 52 16 C72 18, 78 38, 68 56 C62 66, 48 72, 14 68 Z"
                  fill="url(#ts)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M48 44 C48 36, 56 34, 60 40 C64 48, 52 58, 40 54 C28 50, 26 32, 38 24"
                  fill="none" stroke="{INK}" stroke-width="2.4" stroke-linecap="round"/>
            """,
            88, 84,
        ),
        0.50, 0.86,
    )
    sprites["tide_shell_open"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("pl", "50%", "50%", "50%", [(0, "#FFFFFF", 1), (0.6, "#8AF4EB", 0.9), (1, "#5AB4E8", 0)])}</defs>
            <circle cx="46" cy="42" r="28" fill="url(#pl)"/>
            <path d="M12 68 C16 44, 34 40, 74 52 C68 68, 36 76, 12 68 Z" fill="#C492B4" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M14 58 C12 30, 32 10, 56 14 C72 18, 78 32, 72 44 C52 38, 30 42, 14 58 Z" fill="#F8E7CD" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <circle cx="46" cy="44" r="10" fill="#FFFDF2" stroke="{INK}" stroke-width="2.2"/>
            """,
            88, 84,
        ),
        0.50, 0.86,
    )

    # 17. Form blooms: bloom_puff, bloom_stone, bloom_ember (84x96)
    sprites["bloom_puff"] = (
        svg_to_pil(
            f"""<path d="M42 92 C40 72, 42 54, 42 36" fill="none" stroke="{INK}" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M42 74 C30 68, 24 62, 24 55 C32 58, 38 64, 42 69 Z" fill="#77D29E" stroke="{INK}" stroke-width="2"/>
            <circle cx="42" cy="30" r="22" fill="#F4FAFF" stroke="{INK}" stroke-width="2.6"/>
            <circle cx="30" cy="24" r="11" fill="#D4EEFC"/>
            <circle cx="52" cy="26" r="10" fill="#FFFFFF"/>
            <circle cx="42" cy="30" r="6" fill="#A6D9F4" stroke="{INK}" stroke-width="1.8"/>
            """,
            84, 96,
        ),
        0.50, 0.95,
    )
    sprites["bloom_stone"] = (
        svg_to_pil(
            f"""<path d="M42 92 L42 42" fill="none" stroke="{INK}" stroke-width="3.6" stroke-linecap="round"/>
            <path d="M42 74 C54 68, 60 62, 60 55 C52 58, 46 64, 42 69 Z" fill="#6AA89A" stroke="{INK}" stroke-width="2"/>
            <path d="M22 44 C20 28, 32 14, 42 12 C52 14, 64 28, 62 44 C56 50, 28 50, 22 44 Z" fill="#B2A8D8" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M32 42 L42 18 L52 42 Z" fill="#E3DDF6" stroke="{INK}" stroke-width="2"/>
            """,
            84, 96,
        ),
        0.50, 0.95,
    )
    sprites["bloom_ember"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("eb", "50%", "35%", "50%", [(0, "#FFF6B8", 0.9), (0.6, "#FF9048", 0.35), (1, "#FF5238", 0)])}</defs>
            <circle cx="42" cy="32" r="30" fill="url(#eb)"/>
            <path d="M42 92 C40 72, 42 54, 42 38" fill="none" stroke="{INK}" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M22 38 C22 22, 34 10, 42 8 C50 10, 62 22, 62 38 C52 46, 32 46, 22 38 Z" fill="#FF7C44" stroke="{INK}" stroke-width="2.6"/>
            <path d="M32 36 C32 24, 38 16, 42 14 C46 16, 52 24, 52 36 C46 40, 38 40, 32 36 Z" fill="#FFE27A" stroke="{INK}" stroke-width="2"/>
            """,
            84, 96,
        ),
        0.50, 0.95,
    )

    # 18. plug_sleep & plug_awake (140x140)
    sprites["plug_sleep"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("plg", "0%", "0%", "0%", "100%", [(0, "#8C84B8", 1), (1, "#524B80", 1)])}</defs>
            <path d="M20 74 C18 32, 40 14, 70 14 C100 14, 122 32, 120 74 C122 108, 102 126, 70 126 C38 126, 18 108, 20 74 Z"
                  fill="url(#plg)" stroke="{INK}" stroke-width="3.4"/>
            <path d="M32 28 C48 16, 86 16, 104 28 C94 34, 76 32, 68 36 C58 32, 42 34, 32 28 Z" fill="#82D18E" stroke="{INK}" stroke-width="2.2"/>
            <path d="M42 66 Q50 74 58 66" fill="none" stroke="{INK}" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M82 66 Q90 74 98 66" fill="none" stroke="{INK}" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M64 86 Q70 90 76 86" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            """,
            140, 140,
        ),
        0.50, 0.50,
    )
    sprites["plug_awake"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("plga", "0%", "0%", "0%", "100%", [(0, "#9E94CE", 1), (1, "#5E5690", 1)])}</defs>
            <path d="M20 74 C18 32, 40 14, 70 14 C100 14, 122 32, 120 74 C122 108, 102 126, 70 126 C38 126, 18 108, 20 74 Z"
                  fill="url(#plga)" stroke="{INK}" stroke-width="3.4"/>
            <path d="M32 28 C48 16, 86 16, 104 28 C94 34, 76 32, 68 36 C58 32, 42 34, 32 28 Z" fill="#9AE288" stroke="{INK}" stroke-width="2.2"/>
            <circle cx="50" cy="66" r="7" fill="#FFE68C" stroke="{INK}" stroke-width="2.4"/>
            <circle cx="90" cy="66" r="7" fill="#FFE68C" stroke="{INK}" stroke-width="2.4"/>
            <ellipse cx="70" cy="88" rx="7" ry="5" fill="#2D1D48"/>
            """,
            140, 140,
        ),
        0.50, 0.50,
    )

    # 19. icicle (48x108) & frozen_block (88x88)
    sprites["icicle"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("ic", "0%", "0%", "100%", "100%", [(0, "#F2FBFF", 0.96), (0.6, "#96DDF5", 0.94), (1, "#529CD8", 0.94)])}</defs>
            <path d="M10 6 L38 6 L32 48 L24 102 L16 48 Z" fill="url(#ic)" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>
            <path d="M24 8 L24 92 M18 10 L21 48" stroke="#FFFFFF" stroke-width="1.8" opacity="0.7"/>
            """,
            48, 108,
        ),
        0.50, 0.05,
    )
    sprites["frozen_block"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("fb", "0%", "0%", "100%", "100%", [(0, "#E4F8FF", 0.92), (0.55, "#8AD4F2", 0.88), (1, "#4E92D0", 0.90)])}</defs>
            <polygon points="16,14 68,10 78,44 72,76 20,78 10,48" fill="url(#fb)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M44 26 C52 32, 52 52, 44 60 C36 52, 36 32, 44 26 Z" fill="#FFD35A" opacity="0.72"/>
            <path d="M22 22 L42 36 L66 18 M20 62 L44 50 L68 68" fill="none" stroke="#FFFFFF" stroke-width="2" opacity="0.65"/>
            """,
            88, 88,
        ),
        0.50, 0.50,
    )

    # 20. moonblossom (76x84)
    sprites["moonblossom"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("mb", "50%", "38%", "50%", [(0, "#FFFFFF", 0.9), (0.6, "#CBB6FA", 0.35), (1, "#8A6CE0", 0)])}</defs>
            <circle cx="38" cy="34" r="32" fill="url(#mb)"/>
            <path d="M38 78 L38 42" stroke="{INK}" stroke-width="3" stroke-linecap="round"/>
            <path d="M38 44 C20 40, 14 24, 24 14 C30 22, 34 32, 38 40 Z" fill="#DDD0FA" stroke="{INK}" stroke-width="2.2"/>
            <path d="M38 44 C56 40, 62 24, 52 14 C46 22, 42 32, 38 40 Z" fill="#DDD0FA" stroke="{INK}" stroke-width="2.2"/>
            <path d="M38 44 C30 28, 32 14, 38 8 C44 14, 46 28, 38 44 Z" fill="#FFF8FF" stroke="{INK}" stroke-width="2.4"/>
            <circle cx="38" cy="31" r="4.5" fill="#FFE680" stroke="{INK}" stroke-width="1.8"/>
            """,
            76, 84,
        ),
        0.50, 0.93,
    )

    # 21. great_bud_closed & great_bud_open (180x190) — Valley Finale Lotus
    sprites["great_bud_closed"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("gbc", "0%", "0%", "0%", "100%", [(0, "#FFE89A", 1), (0.6, "#FF9A76", 1), (1, "#A84A7E", 1)])}</defs>
            <path d="M90 182 L90 128" stroke="{INK}" stroke-width="6" stroke-linecap="round"/>
            <path d="M90 154 C62 148, 44 134, 42 120 C60 124, 76 136, 90 146 Z" fill="#5EC58D" stroke="{INK}" stroke-width="2.8"/>
            <path d="M90 154 C118 148, 136 134, 138 120 C120 124, 104 136, 90 146 Z" fill="#43A688" stroke="{INK}" stroke-width="2.8"/>
            <path d="M54 128 C44 82, 64 36, 90 20 C116 36, 136 82, 126 128 C108 138, 72 138, 54 128 Z"
                  fill="url(#gbc)" stroke="{INK}" stroke-width="3.2"/>
            <path d="M74 128 C70 90, 78 52, 90 30 C102 52, 110 90, 106 128 Z" fill="#FFF3C4" opacity="0.65" stroke="{INK}" stroke-width="2.2"/>
            """,
            180, 190,
        ),
        0.50, 0.96,
    )
    sprites["great_bud_open"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("gbo", "50%", "42%", "50%", [(0, "#FFFFFF", 0.95), (0.45, "#FFE28A", 0.45), (1, "#FF9466", 0)])}</defs>
            <circle cx="90" cy="84" r="78" fill="url(#gbo)"/>
            <path d="M90 182 L90 124" stroke="{INK}" stroke-width="6" stroke-linecap="round"/>
            <path d="M90 154 C62 148, 44 134, 42 120 C60 124, 76 136, 90 146 Z" fill="#6CD190" stroke="{INK}" stroke-width="2.8"/>
            <path d="M90 154 C118 148, 136 134, 138 120 C120 124, 104 136, 90 146 Z" fill="#43A688" stroke="{INK}" stroke-width="2.8"/>
            <path d="M90 128 C48 118, 22 92, 20 68 C46 72, 70 92, 90 118 Z" fill="#FF8C74" stroke="{INK}" stroke-width="2.8"/>
            <path d="M90 128 C132 118, 158 92, 160 68 C134 72, 110 92, 90 118 Z" fill="#FF8C74" stroke="{INK}" stroke-width="2.8"/>
            <path d="M90 126 C56 96, 46 58, 56 34 C74 52, 84 84, 90 116 Z" fill="#FFC964" stroke="{INK}" stroke-width="2.8"/>
            <path d="M90 126 C124 96, 134 58, 124 34 C106 52, 96 84, 90 116 Z" fill="#FFC964" stroke="{INK}" stroke-width="2.8"/>
            <path d="M90 126 C72 86, 74 44, 90 18 C106 44, 108 86, 90 126 Z" fill="#FFF7CA" stroke="{INK}" stroke-width="2.8"/>
            <circle cx="90" cy="86" r="14" fill="#FFFDF4" stroke="{INK}" stroke-width="2.4"/>
            """,
            180, 190,
        ),
        0.50, 0.96,
    )

    # 22. sign_stone & lantern_post
    sprites["sign_stone"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("ss", "0%", "0%", "0%", "100%", [(0, "#B8B0D4", 1), (1, "#746C9E", 1)])}</defs>
            <path d="M30 116 L26 42 C26 22, 42 12, 60 12 C78 12, 94 22, 94 42 L90 116 Z"
                  fill="url(#ss)" stroke="{INK}" stroke-width="3" stroke-linejoin="round"/>
            <rect x="36" y="30" width="48" height="44" rx="10" fill="#EBE4F6" stroke="{INK}" stroke-width="2.2"/>
            <path d="M28 40 C36 22, 54 14, 68 18 C58 24, 44 26, 36 38 Z" fill="#7AD18C" stroke="{INK}" stroke-width="2"/>
            """,
            120, 122,
        ),
        0.50, 0.95,
    )
    sprites["lantern_post"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("lp", "50%", "50%", "50%", [(0, "#FFF6B8", 0.95), (0.55, "#FFD25A", 0.4), (1, "#FF9A40", 0)])}</defs>
            <path d="M36 146 C34 94, 38 42, 46 20 C52 8, 68 10, 68 24" fill="none" stroke="{INK}" stroke-width="5.2" stroke-linecap="round"/>
            <circle cx="68" cy="40" r="24" fill="url(#lp)"/>
            <path d="M68 24 L68 30 M61 32 C61 28, 75 28, 75 32 L78 46 C74 52, 62 52, 58 46 Z" fill="#FFE688" stroke="{INK}" stroke-width="2.2"/>
            """,
            96, 152,
        ),
        0.38, 0.96,
    )

    # 23. Diegetic sign icons (44x44)
    sprites["icon_tilt"] = (
        svg_to_pil(
            f"""<path d="M8 26 Q22 18 36 26" fill="none" stroke="{INK}" stroke-width="2.8" stroke-linecap="round"/>
            <path d="M13 15 L7 20 L13 25 M31 15 L37 20 L31 25" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round"/>
            <circle cx="22" cy="14" r="5" fill="#FFBE6B" stroke="{INK}" stroke-width="2"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )
    sprites["icon_hop"] = (
        svg_to_pil(
            f"""<path d="M10 32 Q22 28 34 32" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <path d="M22 24 L22 9 M16 15 L22 9 L28 15" fill="none" stroke="{INK}" stroke-width="2.8" stroke-linecap="round" stroke-linejoin="round"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )
    sprites["icon_split"] = (
        svg_to_pil(
            f"""<circle cx="13" cy="24" r="6" fill="#FFBE6B" stroke="{INK}" stroke-width="2"/>
            <circle cx="31" cy="24" r="6" fill="#FFBE6B" stroke="{INK}" stroke-width="2"/>
            <path d="M22 10 L22 20 M18 16 L22 20 L26 16" fill="none" stroke="{INK}" stroke-width="2.4" stroke-linecap="round"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )
    sprites["icon_gather"] = (
        svg_to_pil(
            f"""<circle cx="22" cy="24" r="8" fill="#FFBE6B" stroke="{INK}" stroke-width="2.2"/>
            <path d="M8 24 L13 24 M36 24 L31 24" fill="none" stroke="{INK}" stroke-width="2.4" stroke-linecap="round"/>
            <path d="M22 14 L22 7 M18 11 L22 7 L26 11" fill="none" stroke="{INK}" stroke-width="2.4" stroke-linecap="round"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )

    # 24. Ambient life: fish_a, moth, soft_glow, spark_petal
    sprites["fish_a"] = (
        svg_to_pil(
            f"""<path d="M14 16 C24 7, 38 9, 44 16 C38 23, 24 25, 14 16 L6 22 L8 16 L6 10 Z"
                  fill="#FFA89A" stroke="{INK}" stroke-width="2" stroke-linejoin="round"/>
            <circle cx="37" cy="14.5" r="1.6" fill="{INK}"/>""",
            50, 32,
        ),
        0.50, 0.50,
    )
    sprites["moth"] = (
        svg_to_pil(
            f"""<path d="M24 22 C14 10, 6 12, 8 22 C10 30, 18 28, 24 24 Z" fill="#F8EED8" stroke="{INK}" stroke-width="1.8"/>
            <path d="M24 22 C34 10, 42 12, 40 22 C38 30, 30 28, 24 24 Z" fill="#F8EED8" stroke="{INK}" stroke-width="1.8"/>
            <ellipse cx="24" cy="23" rx="2.5" ry="6" fill="{INK}"/>""",
            48, 38,
        ),
        0.50, 0.50,
    )
    sprites["soft_glow"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("sgl", "50%", "50%", "50%", [(0, "#FFFFFF", 1.0), (0.35, "#FFFFFF", 0.55), (0.7, "#FFFFFF", 0.14), (1, "#FFFFFF", 0.0)])}</defs>
            <circle cx="48" cy="48" r="46" fill="url(#sgl)"/>""",
            96, 96,
        ),
        0.50, 0.50,
    )
    sprites["spark_petal"] = (
        svg_to_pil(
            f"""<path d="M16 4 C22 12, 22 22, 16 28 C10 22, 10 12, 16 4 Z" fill="#FFFFFF"/>""",
            32, 32,
        ),
        0.50, 0.50,
    )

    # 25. Expressive face decals (for Dawnlings!)
    sprites["eye_open"] = (
        svg_to_pil(
            f"""<ellipse cx="16" cy="16" rx="7.2" ry="8.4" fill="{INK}"/>
            <circle cx="13.5" cy="13" r="2.6" fill="#FFFDF4"/>""",
            32, 32,
        ),
        0.50, 0.50,
    )
    sprites["eye_sleep"] = (
        svg_to_pil(
            f"""<path d="M7 15 Q16 22 25 15" fill="none" stroke="{INK}" stroke-width="3.6" stroke-linecap="round"/>""",
            32, 32,
        ),
        0.50, 0.50,
    )
    sprites["eye_brace"] = (
        svg_to_pil(
            f"""<path d="M8 10 L23 16 L8 22" fill="none" stroke="{INK}" stroke-width="3.4" stroke-linecap="round" stroke-linejoin="round"/>""",
            32, 32,
        ),
        0.50, 0.50,
    )
    sprites["cheek"] = (
        svg_to_pil(
            f"""<ellipse cx="14" cy="10" rx="10" ry="6" fill="#FF7C8E" opacity="0.68"/>""",
            28, 20,
        ),
        0.50, 0.50,
    )
    sprites["mouth_smile"] = (
        svg_to_pil(
            f"""<path d="M6 8 Q14 16 22 8" fill="none" stroke="{INK}" stroke-width="3.0" stroke-linecap="round"/>""",
            28, 22,
        ),
        0.50, 0.50,
    )
    sprites["mouth_o"] = (
        svg_to_pil(
            f"""<ellipse cx="14" cy="11" rx="4.5" ry="5.5" fill="{INK}"/>""",
            28, 22,
        ),
        0.50, 0.50,
    )

    # 26. Environmental storytelling & HUD crests
    sprites["ancient_arch"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("ar", "0%", "0%", "0%", "100%", [(0, "#8B84B6", 1), (1, "#4B4474", 1)])}</defs>
            <path d="M26 196 L30 74 C32 30, 62 12, 96 12 C130 12, 160 30, 162 74 L166 196 L134 196 L132 82 C130 56, 114 44, 96 44 C78 44, 62 56, 60 82 L58 196 Z"
                  fill="url(#ar)" stroke="{INK}" stroke-width="3.2" stroke-linejoin="round"/>
            <path d="M40 46 C58 24, 90 14, 120 22 C104 30, 82 28, 64 42 Z" fill="#77CC88" stroke="{INK}" stroke-width="2"/>
            <path d="M32 114 L58 110 M134 142 L162 138 M88 22 L96 36 L104 22" fill="none" stroke="{INK}" stroke-width="2.2" stroke-linecap="round"/>
            """,
            192, 200,
        ),
        0.50, 0.97,
    )
    sprites["glow_mushroom"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("gm", "50%", "40%", "55%", [(0, "#D6FFF8", 0.9), (0.6, "#6AF0DF", 0.35), (1, "#3BB6C8", 0)])}</defs>
            <circle cx="48" cy="40" r="38" fill="url(#gm)"/>
            <path d="M32 82 C30 68, 32 56, 34 46 L42 46 C44 56, 44 68, 42 82 Z" fill="#DDF8F4" stroke="{INK}" stroke-width="2.2"/>
            <path d="M16 48 C18 30, 32 24, 42 26 C52 28, 56 38, 54 48 Z" fill="#7BF0E2" stroke="{INK}" stroke-width="2.4"/>
            <path d="M56 82 C55 72, 56 62, 58 56 L64 56 C66 62, 66 72, 64 82 Z" fill="#DDF8F4" stroke="{INK}" stroke-width="2.0"/>
            <path d="M46 58 C48 44, 58 40, 66 42 C72 44, 76 52, 74 58 Z" fill="#A2F7EC" stroke="{INK}" stroke-width="2.2"/>
            """,
            96, 88,
        ),
        0.50, 0.94,
    )
    sprites["hud_seed"] = (
        svg_to_pil(
            f"""<path d="M22 6 C30 12, 32 24, 27 34 C24 38, 22 40, 22 40 C22 40, 20 38, 17 34 C12 24, 14 12, 22 6 Z"
                  fill="#FFCA4A" stroke="{INK}" stroke-width="2.4"/>
            <ellipse cx="20" cy="18" rx="2.5" ry="5" fill="#FFF8D8" opacity="0.8"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )
    sprites["hud_glimmer"] = (
        svg_to_pil(
            f"""<path d="M22 6 C24 17, 27 20, 38 22 C27 24, 24 27, 22 38 C20 27, 17 24, 6 22 C17 20, 20 17, 22 6 Z"
                  fill="#78F0E4" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )
    sprites["hud_secret"] = (
        svg_to_pil(
            f"""<path d="M22 36 C12 32, 8 20, 14 12 C18 18, 20 26, 22 34 Z" fill="#C9B6FA" stroke="{INK}" stroke-width="2"/>
            <path d="M22 36 C32 32, 36 20, 30 12 C26 18, 24 26, 22 34 Z" fill="#C9B6FA" stroke="{INK}" stroke-width="2"/>
            <path d="M22 36 C16 22, 18 12, 22 6 C26 12, 28 22, 22 36 Z" fill="#FFF4FF" stroke="{INK}" stroke-width="2.2"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )

    # 27. Handcrafted wildflowers, crystal clusters, sea fans & sun waystone
    sprites["wildflower_rose"] = (
        svg_to_pil(
            f"""<path d="M32 76 C30 58, 34 44, 32 30" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <path d="M31 58 C21 56, 15 48, 17 41 C23 43, 28 49, 31 55 Z" fill="#6BCB8B" stroke="{INK}" stroke-width="2.0"/>
            <path d="M33 52 C43 50, 49 42, 47 35 C41 37, 36 43, 33 49 Z" fill="#7AD898" stroke="{INK}" stroke-width="2.0"/>
            <ellipse cx="24" cy="24" rx="10" ry="7" transform="rotate(-28 24 24)" fill="#FFA8C4" stroke="{INK}" stroke-width="2.1"/>
            <ellipse cx="40" cy="24" rx="10" ry="7" transform="rotate(28 40 24)" fill="#FF92B6" stroke="{INK}" stroke-width="2.1"/>
            <ellipse cx="32" cy="17" rx="8" ry="10" fill="#FFC4D8" stroke="{INK}" stroke-width="2.1"/>
            <circle cx="32" cy="25" r="5" fill="#FFE680" stroke="{INK}" stroke-width="1.8"/>""",
            64, 80,
        ),
        0.50, 0.95,
    )
    sprites["wildflower_gold"] = (
        svg_to_pil(
            f"""<path d="M32 76 C34 58, 30 44, 32 28" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <path d="M31 56 C20 53, 16 44, 19 38 C24 41, 29 47, 31 54 Z" fill="#77D48E" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="24" cy="24" r="7" fill="#FFE88A" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="40" cy="24" r="7" fill="#FFD96A" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="32" cy="16" r="7" fill="#FFF3B2" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="32" cy="24" r="5.5" fill="#FF9A68" stroke="{INK}" stroke-width="1.8"/>""",
            64, 80,
        ),
        0.50, 0.95,
    )
    sprites["crystal_cluster"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("cr", "0%", "0%", "0%", "100%", [(0, "#E4FCFF", 1), (0.6, "#88DCF4", 0.92), (1, "#5488D6", 0.96)])}</defs>
            <polygon points="18,82 12,44 26,24 38,44 34,82" fill="url(#cr)" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>
            <polygon points="34,82 32,32 48,10 60,34 54,82" fill="url(#cr)" stroke="{INK}" stroke-width="2.6" stroke-linejoin="round"/>
            <polygon points="52,82 54,48 68,32 74,50 68,82" fill="url(#cr)" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>
            <line x1="46" y1="18" x2="42" y2="66" stroke="#FFFFFF" stroke-width="2.2" opacity="0.65" stroke-linecap="round"/>""",
            84, 86,
        ),
        0.50, 0.96,
    )
    sprites["sea_fan"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("sf", "0%", "100%", "0%", "0%", [(0, "#7C4A9E", 1), (1, "#FF9EB8", 1)])}</defs>
            <path d="M44 86 C44 68, 42 54, 30 34 M44 86 C44 66, 44 46, 44 20 M44 86 C44 68, 46 52, 60 32 M36 52 C26 48, 20 42, 16 32 M52 50 C62 46, 68 40, 72 28"
                  fill="none" stroke="{INK}" stroke-width="5.2" stroke-linecap="round"/>
            <path d="M44 86 C44 68, 42 54, 30 34 M44 86 C44 66, 44 46, 44 20 M44 86 C44 68, 46 52, 60 32 M36 52 C26 48, 20 42, 16 32 M52 50 C62 46, 68 40, 72 28"
                  fill="none" stroke="url(#sf)" stroke-width="3.0" stroke-linecap="round"/>""",
            88, 90,
        ),
        0.50, 0.96,
    )
    sprites["waystone"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("ws", "0%", "0%", "0%", "100%", [(0, "#B8B0DA", 1), (1, "#5F568A", 1)])}</defs>
            <path d="M22 108 L26 36 C28 18, 40 12, 46 12 C52 12, 64 18, 66 36 L70 108 Z"
                  fill="url(#ws)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <circle cx="46" cy="46" r="11" fill="#FFE89A" stroke="{INK}" stroke-width="2.2"/>
            <path d="M46 39 L48 44 L53 46 L48 48 L46 53 L44 48 L39 46 L44 44 Z" fill="#FFFDF0"/>
            <path d="M30 80 C40 74, 52 74, 62 80" fill="none" stroke="{INK}" stroke-width="2.0" opacity="0.65"/>""",
            92, 112,
        ),
        0.50, 0.97,
    )

    return sprites


def pack_atlas(sprites: dict):
    W, H = 1024, 1024
    PAD = 6
    atlas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    items = sorted(sprites.items(), key=lambda kv: -kv[1][0].height)
    x, y, row_h = PAD, PAD, 0
    meta = []

    for name, (im, ax, ay) in items:
        sw, sh = im.size
        if x + sw + PAD > W:
            x = PAD
            y += row_h + PAD
            row_h = 0
        assert y + sh + PAD <= H, f"Atlas overflow at {name}"
        atlas.paste(im, (x, y))
        u0 = x / W
        v0 = y / H
        u1 = (x + sw) / W
        v1 = (y + sh) / H
        meta.append((name, u0, v0, u1, v1, float(sw), float(sh), ax, ay))
        x += sw + PAD
        if sh > row_h:
            row_h = sh

    # Premultiply alpha cleanly so GPU bilinear filtering never bleeds dark fringes
    px = atlas.load()
    for py in range(H):
        for px_i in range(W):
            r, g, b, a = px[px_i, py]
            if a == 0:
                px[px_i, py] = (0, 0, 0, 0)
            elif a < 255:
                f = a / 255.0
                px[px_i, py] = (int(r * f), int(g * f), int(b * f), a)

    atlas.save(os.path.join(OUT_DIR, "atlas.png"))
    with open(os.path.join(OUT_DIR, "atlas.txt"), "w") as f:
        f.write(f"{W} {H} {len(meta)}\n")
        for row in meta:
            f.write(f"{row[0]} {row[1]:.6f} {row[2]:.6f} {row[3]:.6f} {row[4]:.6f} {row[5]:.1f} {row[6]:.1f} {row[7]:.3f} {row[8]:.3f}\n")
    print(f"Packed {len(meta)} handcrafted sprites into atlas.png ({W}x{H})")


def build_paper():
    """Seamless 512x512 cold-press watercolor paper tooth (subtle organic fiber, zero static noise)."""
    S = 512
    rng = random.Random(42)
    # Use periodic sinusoidal/Fourier waves so tiling is 100% seamless with zero seams
    im = Image.new("RGBA", (S, S))
    px = im.load()
    # Precompute small smooth noise grid for organic fiber
    G = 64
    grid = [[rng.random() for _ in range(G)] for _ in range(G)]
    grid2 = [[rng.random() for _ in range(G)] for _ in range(G)]

    def sample_tile(g, u, v):
        x = u * G
        y = v * G
        x0 = int(x) % G
        y0 = int(y) % G
        x1 = (x0 + 1) % G
        y1 = (y0 + 1) % G
        fx = x - int(x)
        fy = y - int(y)
        fx = fx * fx * (3 - 2 * fx)
        fy = fy * fy * (3 - 2 * fy)
        a = g[y0][x0] * (1 - fx) + g[y0][x1] * fx
        b = g[y1][x0] * (1 - fx) + g[y1][x1] * fx
        return a * (1 - fy) + b * fy

    for y in range(S):
        v = y / S
        for x in range(S):
            u = x / S
            # Multi-scale smooth cold-press tooth + gentle laid fiber
            low = sample_tile(grid, u, v)
            mid = sample_tile(grid2, (u * 3.0) % 1.0, (v * 3.0) % 1.0)
            fiber = 0.5 + 0.25 * math.sin(u * math.tau * 24.0 + low * 2.5) * math.cos(v * math.tau * 18.0 + mid * 2.5)
            r = int(max(0, min(255, (0.46 + 0.08 * low) * 255)))
            g = int(max(0, min(255, (0.46 + 0.08 * mid) * 255)))
            b = int(max(0, min(255, (0.44 + 0.12 * fiber) * 255)))
            a = int(max(0, min(255, (0.42 + 0.16 * (0.6 * low + 0.4 * mid)) * 255)))
            px[x, y] = (r, g, b, a)
    im.save(os.path.join(OUT_DIR, "paper.png"))
    print("Built seamless cold-press paper.png")


def build_marks():
    """Seamless 512x512 hand-inked botanical strata hatching & pebble strokes."""
    S = 512
    rng = random.Random(108)
    # R: fine pebbles/fossils, G: subtle grass-hill strokes, B: cave rock hatching, A: dash band strokes
    chans = [Image.new("L", (S, S), 0) for _ in range(4)]
    draws = [ImageDraw.Draw(c) for c in chans]

    def tile_line(d, x0, y0, x1, y1, w, val):
        for ox in (-S, 0, S):
            for oy in (-S, 0, S):
                d.line([(x0 + ox, y0 + oy), (x1 + ox, y1 + oy)], fill=val, width=w)

    def tile_ellipse(d, cx, cy, rx, ry, val):
        for ox in (-S, 0, S):
            for oy in (-S, 0, S):
                d.ellipse([cx + ox - rx, cy + oy - ry, cx + ox + rx, cy + oy + ry], fill=val)

    # R: restrained organic mineral flecks
    for _ in range(110):
        cx, cy = rng.uniform(0, S), rng.uniform(0, S)
        rx, ry = rng.uniform(2.0, 5.5), rng.uniform(1.2, 3.2)
        tile_ellipse(draws[0], cx, cy, rx, ry, rng.randint(140, 230))

    # G: gentle slanted hill brush dashes
    for _ in range(160):
        cx, cy = rng.uniform(0, S), rng.uniform(0, S)
        ln = rng.uniform(10, 26)
        ang = rng.uniform(-0.35, 0.35)
        tile_line(draws[1], cx, cy, cx + math.cos(ang) * ln, cy + math.sin(ang) * ln, 2, rng.randint(150, 240))

    # B: cavern cross-hatch pen strokes
    for _ in range(180):
        cx, cy = rng.uniform(0, S), rng.uniform(0, S)
        ln = rng.uniform(14, 32)
        ang = rng.uniform(0.65, 0.95)
        tile_line(draws[2], cx, cy, cx + math.cos(ang) * ln, cy + math.sin(ang) * ln, 2, rng.randint(140, 230))

    # A: horizontal dashed strata lines
    for y_row in range(0, S, 32):
        x = rng.uniform(0, 24)
        while x < S:
            seg = rng.uniform(16, 44)
            tile_line(draws[3], x, y_row + rng.uniform(-2, 2), x + seg, y_row + rng.uniform(-2, 2), 3, 220)
            x += seg + rng.uniform(18, 42)

    merged = Image.merge("RGBA", [c.filter(ImageFilter.GaussianBlur(0.5)) for c in chans])
    merged.save(os.path.join(OUT_DIR, "marks.png"))
    print("Built seamless botanical marks.png")


def build_font():
    """Crisp NotoSerif-Bold bitmap font atlas (ASCII 32..126) for poetic UI & signage."""
    font_path = "/usr/share/fonts/noto/NotoSerif-Bold.ttf"
    if not os.path.exists(font_path):
        font_path = "/usr/share/fonts/liberation/LiberationSerif-Bold.ttf"
    font = ImageFont.truetype(font_path, 40)
    W, H = 512, 512
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    draw = ImageDraw.Draw(im)
    x, y, row_h = 4, 4, 0
    glyphs = []
    for code in range(32, 127):
        ch = chr(code)
        bbox = font.getbbox(ch)
        gw = max(1, bbox[2] - bbox[0] + 6)
        gh = max(1, bbox[3] - bbox[1] + 6)
        adv = font.getlength(ch)
        if x + gw + 4 > W:
            x = 4
            y += row_h + 4
            row_h = 0
        draw.text((x + 3 - bbox[0], y + 3 - bbox[1]), ch, font=font, fill=(255, 255, 255, 255))
        glyphs.append((code, x / W, y / H, (x + gw) / W, (y + gh) / H, float(gw), float(gh), float(bbox[0] - 3), float(bbox[1] - 3), float(adv)))
        x += gw + 4
        if gh > row_h:
            row_h = gh
    # Premultiply
    px = im.load()
    for py in range(H):
        for px_i in range(W):
            r, g, b, a = px[px_i, py]
            px[px_i, py] = (a, a, a, a)
    im.save(os.path.join(OUT_DIR, "font.png"))
    with open(os.path.join(OUT_DIR, "font.txt"), "w") as f:
        f.write(f"{W} {H} 40.0 {len(glyphs)}\n")
        for g in glyphs:
            f.write(f"{g[0]} {g[1]:.6f} {g[2]:.6f} {g[3]:.6f} {g[4]:.6f} {g[5]:.1f} {g[6]:.1f} {g[7]:.1f} {g[8]:.1f} {g[9]:.2f}\n")
    print(f"Built NotoSerif font atlas ({len(glyphs)} glyphs)")


if __name__ == "__main__":
    sprites = build_sprites()
    pack_atlas(sprites)
    build_paper()
    build_marks()
    build_font()
