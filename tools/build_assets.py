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

    # 28. Expanded Botanical Glade & Canopy Flora (+20)
    sprites["wildflower_iris"] = (
        svg_to_pil(
            f"""<path d="M32 82 C30 62, 34 46, 32 28" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <path d="M31 66 C20 56, 16 44, 18 32 C24 42, 29 52, 31 62 Z" fill="#5FC48C" stroke="{INK}" stroke-width="2.0"/>
            <path d="M33 62 C44 54, 48 42, 46 30 C40 40, 35 50, 33 60 Z" fill="#77D494" stroke="{INK}" stroke-width="2.0"/>
            <path d="M32 28 C18 28, 12 20, 18 14 C25 14, 30 20, 32 26 Z" fill="#A682E6" stroke="{INK}" stroke-width="2.1"/>
            <path d="M32 28 C46 28, 52 20, 46 14 C39 14, 34 20, 32 26 Z" fill="#8D66D4" stroke="{INK}" stroke-width="2.1"/>
            <path d="M32 28 C25 14, 28 6, 32 6 C36 6, 39 14, 32 28 Z" fill="#D4BAFA" stroke="{INK}" stroke-width="2.1"/>
            <circle cx="32" cy="24" r="3.5" fill="#FFE680"/>""",
            64, 86,
        ),
        0.50, 0.95,
    )
    sprites["wildflower_bluebell"] = (
        svg_to_pil(
            f"""<path d="M26 88 C22 58, 26 24, 44 14 C52 10, 58 14, 56 22" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <path d="M25 70 C14 66, 10 56, 14 48 C20 54, 24 62, 26 68 Z" fill="#68C88E" stroke="{INK}" stroke-width="2.0"/>
            <path d="M34 24 C26 24, 24 34, 22 40 C28 38, 34 38, 38 40 C38 32, 38 24, 34 24 Z" fill="#8AC2FA" stroke="{INK}" stroke-width="2.0"/>
            <path d="M48 20 C40 20, 38 30, 36 36 C42 34, 48 34, 52 36 C52 28, 52 20, 48 20 Z" fill="#A8D6FF" stroke="{INK}" stroke-width="2.0"/>
            <path d="M56 26 C50 26, 48 34, 46 40 C51 38, 56 38, 59 40 C59 33, 59 26, 56 26 Z" fill="#78B0EE" stroke="{INK}" stroke-width="2.0"/>""",
            68, 92,
        ),
        0.38, 0.95,
    )
    sprites["clover_patch"] = (
        svg_to_pil(
            f"""<path d="M24 44 C18 32, 18 24, 22 18 M40 44 C46 32, 46 24, 42 18" fill="none" stroke="{INK}" stroke-width="2.0" stroke-linecap="round"/>
            <circle cx="17" cy="20" r="7" fill="#67C78C" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="27" cy="18" r="7" fill="#82D98D" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="22" cy="11" r="7" fill="#9EE27B" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="38" cy="22" r="6.5" fill="#4BAE86" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="47" cy="20" r="6.5" fill="#77D48E" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="42" cy="13" r="6.5" fill="#A2E482" stroke="{INK}" stroke-width="2.0"/>""",
            64, 48,
        ),
        0.50, 0.92,
    )
    sprites["dandelion_puff"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("dp", "50%", "50%", "50%", [(0, "#FFFFFF", 0.95), (0.65, "#EFF6FF", 0.72), (1, "#D4E8FA", 0.0)])}</defs>
            <path d="M32 88 C30 66, 33 48, 32 30" fill="none" stroke="{INK}" stroke-width="2.4" stroke-linecap="round"/>
            <path d="M31 74 C18 72, 12 64, 15 56 C22 60, 28 66, 31 72 Z" fill="#6ACA8E" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="32" cy="26" r="20" fill="url(#dp)" stroke="{INK}" stroke-width="1.6" stroke-dasharray="2 3"/>
            <circle cx="32" cy="26" r="4.5" fill="#E8D89A" stroke="{INK}" stroke-width="1.8"/>""",
            64, 92,
        ),
        0.50, 0.96,
    )
    sprites["dew_grass_a"] = (
        svg_to_pil(
            f"""<path d="M24 72 C20 48, 12 28, 8 12 C16 26, 22 46, 26 72 Z" fill="#52B686" stroke="{INK}" stroke-width="2.0"/>
            <path d="M27 72 C28 44, 34 22, 44 8 C37 26, 31 46, 29 72 Z" fill="#8EE07E" stroke="{INK}" stroke-width="2.0"/>
            <path d="M30 72 C36 52, 44 38, 52 28 C44 42, 36 56, 32 72 Z" fill="#67C98C" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="43" cy="11" r="3.4" fill="#D8FFF8" stroke="{INK}" stroke-width="1.5"/>""",
            58, 76,
        ),
        0.48, 0.95,
    )
    sprites["dew_grass_b"] = (
        svg_to_pil(
            f"""<path d="M18 68 C14 46, 8 30, 12 14 C16 30, 18 46, 21 68 Z" fill="#77D48E" stroke="{INK}" stroke-width="2.0"/>
            <path d="M23 68 C26 42, 32 24, 28 8 C34 24, 30 44, 26 68 Z" fill="#46A986" stroke="{INK}" stroke-width="2.0"/>
            <path d="M28 68 C34 48, 42 34, 48 22 C41 38, 34 52, 30 68 Z" fill="#9EE27B" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="12" cy="17" r="3.0" fill="#D8FFF8" stroke="{INK}" stroke-width="1.4"/>""",
            56, 72,
        ),
        0.46, 0.95,
    )
    sprites["bamboo_stalk"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("bm", "0%", "0%", "100%", "0%", [(0, "#389476", 1), (0.5, "#8AD982", 1), (1, "#2A7A68", 1)])}</defs>
            <rect x="29" y="14" width="12" height="162" rx="4" fill="url(#bm)" stroke="{INK}" stroke-width="2.4"/>
            <path d="M27 56 L43 56 M27 98 L43 98 M27 140 L43 140" stroke="{INK}" stroke-width="2.8" stroke-linecap="round"/>
            <path d="M29 54 C14 48, 6 38, 10 30 C18 34, 24 44, 29 52 Z" fill="#98E27E" stroke="{INK}" stroke-width="2.0"/>
            <path d="M41 94 C56 88, 64 78, 60 70 C52 74, 46 84, 41 92 Z" fill="#7CD488" stroke="{INK}" stroke-width="2.0"/>""",
            70, 180,
        ),
        0.50, 0.97,
    )
    sprites["bamboo_shoot"] = (
        svg_to_pil(
            f"""<path d="M20 76 L28 14 L38 76 Z" fill="#9AE07E" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>
            <path d="M21 56 L36 46 M23 38 L34 32" stroke="{INK}" stroke-width="2.0"/>
            <path d="M36 76 C44 64, 52 56, 56 46 C48 52, 42 62, 36 74 Z" fill="#52B686" stroke="{INK}" stroke-width="2.0"/>""",
            62, 80,
        ),
        0.48, 0.95,
    )
    sprites["lotus_leaf"] = (
        svg_to_pil(
            f"""<path d="M12 24 C10 12, 26 6, 44 8 C62 10, 74 18, 72 28 C70 38, 52 44, 34 42 C24 40, 14 34, 12 24 Z"
                  fill="#52BA88" stroke="{INK}" stroke-width="2.4"/>
            <path d="M42 24 L68 18" stroke="{INK}" stroke-width="2.0" opacity="0.65"/>
            <path d="M22 22 L42 24 L28 34 M42 24 L56 34" fill="none" stroke="#9EE89E" stroke-width="1.8" opacity="0.65"/>""",
            84, 48,
        ),
        0.50, 0.55,
    )
    sprites["lotus_flower"] = (
        svg_to_pil(
            f"""<path d="M36 52 C18 48, 8 36, 12 24 C22 28, 30 38, 36 48 Z" fill="#FF9EC0" stroke="{INK}" stroke-width="2.2"/>
            <path d="M36 52 C54 48, 64 36, 60 24 C50 28, 42 38, 36 48 Z" fill="#FF9EC0" stroke="{INK}" stroke-width="2.2"/>
            <path d="M36 52 C22 40, 20 22, 26 12 C32 22, 34 36, 36 48 Z" fill="#FFC2D8" stroke="{INK}" stroke-width="2.2"/>
            <path d="M36 52 C50 40, 52 22, 46 12 C40 22, 38 36, 36 48 Z" fill="#FFC2D8" stroke="{INK}" stroke-width="2.2"/>
            <path d="M36 52 C30 34, 32 16, 36 8 C40 16, 42 34, 36 52 Z" fill="#FFF2F8" stroke="{INK}" stroke-width="2.2"/>
            <circle cx="36" cy="40" r="5" fill="#FFE680" stroke="{INK}" stroke-width="1.8"/>""",
            72, 60,
        ),
        0.50, 0.88,
    )
    sprites["berry_bush"] = (
        svg_to_pil(
            f"""<path d="M14 68 C8 46, 22 24, 42 26 C52 14, 74 18, 78 36 C92 40, 92 60, 80 68 Z"
                  fill="#2D8A7A" stroke="{INK}" stroke-width="2.6" stroke-linejoin="round"/>
            <path d="M22 64 C20 46, 34 34, 52 38 C64 32, 78 44, 76 64 Z" fill="#4EB488"/>
            <circle cx="32" cy="48" r="4.5" fill="#FF8C72" stroke="{INK}" stroke-width="1.8"/>
            <circle cx="52" cy="36" r="4.5" fill="#FFB26B" stroke="{INK}" stroke-width="1.8"/>
            <circle cx="66" cy="50" r="4.5" fill="#FF8C72" stroke="{INK}" stroke-width="1.8"/>
            <circle cx="44" cy="56" r="4.0" fill="#FFE27A" stroke="{INK}" stroke-width="1.8"/>""",
            96, 74,
        ),
        0.50, 0.94,
    )
    sprites["thistle_plume"] = (
        svg_to_pil(
            f"""<path d="M32 94 L32 38" stroke="{INK}" stroke-width="2.8" stroke-linecap="round"/>
            <path d="M32 72 C18 68, 12 60, 14 52 C22 56, 28 62, 32 68 Z" fill="#4FA684" stroke="{INK}" stroke-width="2.0"/>
            <path d="M32 58 C46 54, 52 46, 50 38 C42 42, 36 48, 32 54 Z" fill="#64BF8C" stroke="{INK}" stroke-width="2.0"/>
            <ellipse cx="32" cy="32" rx="10" ry="12" fill="#4D7E76" stroke="{INK}" stroke-width="2.2"/>
            <path d="M22 24 C20 12, 26 8, 32 10 C38 8, 44 12, 42 24 Z" fill="#E87CB4" stroke="{INK}" stroke-width="2.0"/>""",
            64, 98,
        ),
        0.50, 0.96,
    )
    sprites["amber_leaf_branch"] = (
        svg_to_pil(
            f"""<path d="M40 132 C38 92, 42 52, 54 16" fill="none" stroke="{INK}" stroke-width="3.6" stroke-linecap="round"/>
            <path d="M39 102 C20 96, 12 82, 16 70 C28 76, 36 86, 40 96 Z" fill="#F2945C" stroke="{INK}" stroke-width="2.1"/>
            <path d="M42 86 C60 80, 68 66, 64 54 C52 60, 44 70, 42 80 Z" fill="#FFB85C" stroke="{INK}" stroke-width="2.1"/>
            <path d="M44 62 C26 56, 20 44, 24 32 C34 38, 40 48, 44 56 Z" fill="#FFE074" stroke="{INK}" stroke-width="2.1"/>
            <path d="M48 40 C62 34, 68 24, 64 14 C56 18, 50 28, 48 34 Z" fill="#F68264" stroke="{INK}" stroke-width="2.1"/>""",
            80, 138,
        ),
        0.50, 0.96,
    )
    sprites["autumn_fern"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("af", "0%", "100%", "0%", "0%", [(0, "#B84A58", 1), (0.6, "#EB8258", 1), (1, "#FFD06B", 1)])}</defs>
            <path d="M36 114 C34 78, 38 40, 46 12" fill="none" stroke="{INK}" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M36 96 C20 88, 12 76, 14 68 C24 72, 32 82, 36 88 Z" fill="url(#af)" stroke="{INK}" stroke-width="2.0"/>
            <path d="M37 84 C52 76, 62 66, 60 56 C50 62, 42 72, 37 78 Z" fill="url(#af)" stroke="{INK}" stroke-width="2.0"/>
            <path d="M39 62 C24 54, 18 42, 20 34 C29 40, 35 48, 39 56 Z" fill="url(#af)" stroke="{INK}" stroke-width="2.0"/>
            <path d="M41 48 C54 40, 60 30, 58 22 C49 28, 44 36, 41 42 Z" fill="url(#af)" stroke="{INK}" stroke-width="2.0"/>""",
            72, 120,
        ),
        0.50, 0.96,
    )
    sprites["willow_drape"] = (
        svg_to_pil(
            f"""<path d="M24 4 C22 48, 28 96, 24 148 M42 4 C44 52, 38 98, 44 138" fill="none" stroke="{INK}" stroke-width="2.4" stroke-linecap="round"/>
            <ellipse cx="18" cy="36" rx="5" ry="10" fill="#82D696" stroke="{INK}" stroke-width="1.7"/>
            <ellipse cx="29" cy="68" rx="5" ry="10" fill="#67C28E" stroke="{INK}" stroke-width="1.7"/>
            <ellipse cx="20" cy="102" rx="5" ry="10" fill="#A6E688" stroke="{INK}" stroke-width="1.7"/>
            <ellipse cx="46" cy="46" rx="5" ry="10" fill="#9CE084" stroke="{INK}" stroke-width="1.7"/>
            <ellipse cx="38" cy="84" rx="5" ry="10" fill="#70CA92" stroke="{INK}" stroke-width="1.7"/>
            <ellipse cx="45" cy="118" rx="5" ry="9" fill="#B2EB8C" stroke="{INK}" stroke-width="1.7"/>""",
            64, 154,
        ),
        0.50, 0.04,
    )
    sprites["cave_root"] = (
        svg_to_pil(
            f"""<path d="M36 4 C34 36, 20 62, 26 98 C28 114, 22 128, 16 142" fill="none" stroke="{INK}" stroke-width="7.0" stroke-linecap="round"/>
            <path d="M36 4 C34 36, 20 62, 26 98 C28 114, 22 128, 16 142" fill="none" stroke="#543664" stroke-width="3.6" stroke-linecap="round"/>
            <path d="M28 54 C42 68, 52 84, 48 106" fill="none" stroke="{INK}" stroke-width="5.2" stroke-linecap="round"/>
            <path d="M28 54 C42 68, 52 84, 48 106" fill="none" stroke="#6E4880" stroke-width="2.6" stroke-linecap="round"/>""",
            64, 148,
        ),
        0.52, 0.04,
    )
    sprites["moss_rock_a"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("mra", "0%", "0%", "0%", "100%", [(0, "#8E8AA8", 1), (1, "#4C4772", 1)])}</defs>
            <path d="M12 68 C10 38, 28 18, 52 18 C78 18, 96 36, 94 68 Z" fill="url(#mra)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M20 34 C32 16, 62 14, 78 26 C68 34, 52 30, 42 36 C32 32, 26 38, 20 34 Z" fill="#7FD884" stroke="{INK}" stroke-width="2.1"/>""",
            106, 74,
        ),
        0.50, 0.94,
    )
    sprites["moss_rock_b"] = (
        svg_to_pil(
            f"""<path d="M10 56 C12 30, 26 16, 44 18 C62 20, 74 36, 72 56 Z" fill="#6C6694" stroke="{INK}" stroke-width="2.6" stroke-linejoin="round"/>
            <path d="M18 28 C28 16, 48 16, 58 26 C50 30, 40 28, 32 32 Z" fill="#63C786" stroke="{INK}" stroke-width="2.0"/>""",
            82, 62,
        ),
        0.50, 0.94,
    )
    sprites["hollow_log"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("hl", "0%", "0%", "0%", "100%", [(0, "#7E5C6E", 1), (1, "#442E48", 1)])}</defs>
            <path d="M14 58 L22 24 C44 18, 86 18, 108 24 L116 58 Z" fill="url(#hl)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <ellipse cx="108" cy="41" rx="10" ry="17" fill="#2A1A36" stroke="{INK}" stroke-width="2.6"/>
            <path d="M32 22 C46 14, 68 14, 82 22 C70 28, 52 24, 42 28 Z" fill="#7CD886" stroke="{INK}" stroke-width="2.0"/>""",
            128, 64,
        ),
        0.50, 0.94,
    )
    sprites["fg_canopy_branch"] = (
        svg_to_pil(
            f"""<path d="M8 24 C48 34, 92 22, 138 42 C158 50, 174 44, 186 38 L186 12 L8 6 Z" fill="#130A26"/>
            <path d="M46 28 C40 48, 44 64, 54 74 C56 58, 54 42, 54 28 Z" fill="#160C2A"/>
            <path d="M110 34 C102 58, 106 82, 118 92 C118 72, 118 52, 118 34 Z" fill="#160C2A"/>""",
            192, 102,
        ),
        0.50, 0.08,
    )

    # 29. Fungal / Grotto Bioluminescence (+11)
    sprites["shroom_tall_cyan"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("stc", "50%", "25%", "55%", [(0, "#D8FFF8", 0.9), (0.6, "#5CE8E2", 0.35), (1, "#2A8EA8", 0)])}</defs>
            <circle cx="38" cy="34" r="32" fill="url(#stc)"/>
            <path d="M34 114 C32 82, 34 52, 36 32 L44 32 C46 52, 46 82, 44 114 Z" fill="#DFF7F4" stroke="{INK}" stroke-width="2.4"/>
            <path d="M14 38 C16 14, 34 8, 40 8 C46 8, 62 16, 62 38 C48 34, 28 34, 14 38 Z" fill="#68F2E4" stroke="{INK}" stroke-width="2.6"/>
            <circle cx="32" cy="22" r="3.5" fill="#EEFFFC"/><circle cx="48" cy="26" r="2.8" fill="#EEFFFC"/>""",
            76, 120,
        ),
        0.50, 0.96,
    )
    sprites["shroom_amber"] = (
        svg_to_pil(
            f"""<path d="M26 74 C24 58, 26 44, 28 34 L36 34 C38 44, 38 58, 36 74 Z" fill="#FBEBD0" stroke="{INK}" stroke-width="2.2"/>
            <path d="M12 38 C14 20, 26 16, 32 16 C38 16, 50 20, 52 38 Z" fill="#FFB25A" stroke="{INK}" stroke-width="2.4"/>
            <path d="M50 74 C49 62, 50 52, 52 46 L58 46 C60 52, 60 62, 58 74 Z" fill="#FBEBD0" stroke="{INK}" stroke-width="2.0"/>
            <path d="M40 48 C42 36, 50 32, 55 32 C60 32, 68 36, 70 48 Z" fill="#FFD66B" stroke="{INK}" stroke-width="2.2"/>""",
            78, 80,
        ),
        0.48, 0.95,
    )
    sprites["shroom_violet"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("sv", "0%", "0%", "0%", "100%", [(0, "#D4AEFF", 1), (1, "#724CC2", 1)])}</defs>
            <path d="M32 82 C30 64, 32 48, 34 38 L44 38 C46 48, 46 64, 44 82 Z" fill="#ECE2FA" stroke="{INK}" stroke-width="2.3"/>
            <path d="M12 42 C14 16, 30 10, 39 10 C48 10, 64 16, 66 42 C50 38, 28 38, 12 42 Z" fill="url(#sv)" stroke="{INK}" stroke-width="2.6"/>
            <circle cx="28" cy="25" r="3.8" fill="#FFF2FF" opacity="0.85"/>
            <circle cx="46" cy="22" r="3.0" fill="#FFF2FF" opacity="0.85"/>""",
            78, 88,
        ),
        0.50, 0.95,
    )
    sprites["shroom_shelf"] = (
        svg_to_pil(
            f"""<path d="M10 34 C24 14, 52 12, 64 26 C52 34, 28 36, 10 34 Z" fill="#A680E8" stroke="{INK}" stroke-width="2.3"/>
            <path d="M18 48 C30 34, 52 32, 60 44 C48 50, 30 50, 18 48 Z" fill="#7BF0DE" stroke="{INK}" stroke-width="2.2"/>
            <path d="M12 60 C22 50, 40 50, 48 58 C38 62, 22 62, 12 60 Z" fill="#D4BAFA" stroke="{INK}" stroke-width="2.0"/>""",
            74, 68,
        ),
        0.22, 0.65,
    )
    sprites["shroom_parasol"] = (
        svg_to_pil(
            f"""<path d="M44 104 C42 74, 44 46, 46 28 L52 28 C54 46, 54 74, 52 104 Z" fill="#EAF6FA" stroke="{INK}" stroke-width="2.3"/>
            <path d="M10 36 C20 12, 40 8, 49 8 C58 8, 78 12, 88 36 C70 30, 28 30, 10 36 Z" fill="#92E6FA" stroke="{INK}" stroke-width="2.6"/>
            <path d="M24 34 L20 44 M38 32 L36 44 M60 32 L62 44 M74 34 L78 44" stroke="#E0FAFF" stroke-width="1.8" stroke-linecap="round"/>""",
            98, 110,
        ),
        0.50, 0.96,
    )
    sprites["spore_pod"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("sp", "50%", "42%", "50%", [(0, "#FFFFFF", 0.95), (0.55, "#A8F6EA", 0.65), (1, "#5CC2D8", 0.0)])}</defs>
            <path d="M32 78 C30 62, 32 48, 32 36" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <circle cx="32" cy="28" r="24" fill="url(#sp)"/>
            <ellipse cx="32" cy="28" rx="13" ry="16" fill="#C4FFF6" stroke="{INK}" stroke-width="2.3"/>
            <circle cx="29" cy="23" r="3.5" fill="#FFE680"/><circle cx="36" cy="31" r="2.8" fill="#FFE680"/>""",
            64, 84,
        ),
        0.50, 0.95,
    )
    sprites["glow_lichen"] = (
        svg_to_pil(
            f"""<path d="M12 6 C14 34, 10 62, 16 84 M28 6 C30 42, 24 72, 30 98 M44 6 C46 32, 42 58, 46 78"
                  fill="none" stroke="{INK}" stroke-width="3.6" stroke-linecap="round"/>
            <path d="M12 6 C14 34, 10 62, 16 84 M28 6 C30 42, 24 72, 30 98 M44 6 C46 32, 42 58, 46 78"
                  fill="none" stroke="#7AEEDC" stroke-width="1.8" stroke-linecap="round"/>
            <circle cx="16" cy="85" r="3" fill="#D8FFF8"/><circle cx="30" cy="99" r="3.5" fill="#D8FFF8"/><circle cx="46" cy="79" r="2.8" fill="#D8FFF8"/>""",
            58, 108,
        ),
        0.50, 0.04,
    )
    sprites["lantern_pod"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("lpd", "50%", "65%", "45%", [(0, "#FFF8C8", 0.95), (0.6, "#FFB85A", 0.35), (1, "#FF7E4A", 0)])}</defs>
            <circle cx="32" cy="64" r="28" fill="url(#lpd)"/>
            <path d="M32 4 C30 22, 34 38, 32 50" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <path d="M32 48 C42 54, 44 68, 32 80 C20 68, 22 54, 32 48 Z" fill="#FFE07D" stroke="{INK}" stroke-width="2.3"/>""",
            64, 96,
        ),
        0.50, 0.04,
    )
    sprites["mycelium_arch"] = (
        svg_to_pil(
            f"""<path d="M14 114 C16 56, 36 16, 68 16 C100 16, 120 56, 122 114" fill="none" stroke="{INK}" stroke-width="12" stroke-linecap="round"/>
            <path d="M14 114 C16 56, 36 16, 68 16 C100 16, 120 56, 122 114" fill="none" stroke="#7A5AA8" stroke-width="7" stroke-linecap="round"/>
            <circle cx="40" cy="28" r="4" fill="#8AF4E6"/><circle cx="96" cy="28" r="4" fill="#8AF4E6"/>""",
            136, 122,
        ),
        0.50, 0.96,
    )
    sprites["shroom_tiny_cluster"] = (
        svg_to_pil(
            f"""<path d="M16 44 L16 28 M28 44 L28 22 M40 44 L40 30" stroke="{INK}" stroke-width="2.8" stroke-linecap="round"/>
            <path d="M8 30 C10 20, 22 20, 24 30 Z" fill="#7BF0E2" stroke="{INK}" stroke-width="1.8"/>
            <path d="M20 24 C22 12, 34 12, 36 24 Z" fill="#C2A6FF" stroke="{INK}" stroke-width="1.8"/>
            <path d="M32 32 C34 22, 46 22, 48 32 Z" fill="#92F2CE" stroke="{INK}" stroke-width="1.8"/>""",
            56, 50,
        ),
        0.50, 0.94,
    )
    sprites["fg_vine_curtain"] = (
        svg_to_pil(
            f"""<path d="M16 4 C14 48, 22 92, 16 146 M48 4 C54 62, 44 108, 52 162 M84 4 C80 42, 88 86, 82 132"
                  fill="none" stroke="#130926" stroke-width="6.5" stroke-linecap="round"/>
            <ellipse cx="14" cy="48" rx="8" ry="14" fill="#180D2E"/>
            <ellipse cx="50" cy="86" rx="9" ry="15" fill="#180D2E"/>
            <ellipse cx="84" cy="64" rx="8" ry="14" fill="#180D2E"/>""",
            102, 170,
        ),
        0.50, 0.04,
    )

    # 30. Aquatic / Pearl Tides / Abyssal Reef (+14)
    sprites["coral_brain"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("cbr", "0%", "0%", "0%", "100%", [(0, "#FFB0B8", 1), (1, "#C84E72", 1)])}</defs>
            <path d="M12 68 C10 34, 28 16, 48 16 C68 16, 86 34, 84 68 Z" fill="url(#cbr)" stroke="{INK}" stroke-width="2.6"/>
            <path d="M24 52 C28 38, 40 36, 44 48 M48 32 C54 24, 66 28, 66 42 M32 28 C38 20, 48 22, 50 30"
                  fill="none" stroke="#FFE4EA" stroke-width="2.2" stroke-linecap="round" opacity="0.75"/>""",
            96, 74,
        ),
        0.50, 0.94,
    )
    sprites["coral_staghorn"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("csg", "0%", "100%", "0%", "0%", [(0, "#24869E", 1), (1, "#7EF0E0", 1)])}</defs>
            <path d="M48 96 L48 56 M48 64 L26 40 M26 40 L18 22 M26 40 L36 24 M48 56 L48 16 M48 62 L70 38 M70 38 L78 20 M70 38 L58 22"
                  fill="none" stroke="{INK}" stroke-width="9.5" stroke-linecap="round" stroke-linejoin="round"/>
            <path d="M48 96 L48 56 M48 64 L26 40 M26 40 L18 22 M26 40 L36 24 M48 56 L48 16 M48 62 L70 38 M70 38 L78 20 M70 38 L58 22"
                  fill="none" stroke="url(#csg)" stroke-width="5.2" stroke-linecap="round" stroke-linejoin="round"/>""",
            96, 102,
        ),
        0.50, 0.95,
    )
    sprites["coral_tube"] = (
        svg_to_pil(
            f"""<rect x="16" y="34" width="14" height="50" rx="6" fill="#F08A78" stroke="{INK}" stroke-width="2.3"/>
            <ellipse cx="23" cy="34" rx="7" ry="3.5" fill="#5D2452" stroke="{INK}" stroke-width="1.8"/>
            <rect x="34" y="18" width="16" height="66" rx="7" fill="#FFB272" stroke="{INK}" stroke-width="2.3"/>
            <ellipse cx="42" cy="18" rx="8" ry="4" fill="#5D2452" stroke="{INK}" stroke-width="1.8"/>
            <rect x="54" y="38" width="14" height="46" rx="6" fill="#E6728C" stroke="{INK}" stroke-width="2.3"/>
            <ellipse cx="61" cy="38" rx="7" ry="3.5" fill="#5D2452" stroke="{INK}" stroke-width="1.8"/>""",
            84, 90,
        ),
        0.50, 0.95,
    )
    sprites["sea_anemone_rose"] = (
        svg_to_pil(
            f"""<path d="M22 68 L26 46 L50 46 L54 68 Z" fill="#C4588E" stroke="{INK}" stroke-width="2.4"/>
            <path d="M26 48 C18 34, 12 24, 14 14 M32 46 C28 30, 26 20, 28 10 M38 46 C38 28, 38 18, 38 8 M44 46 C48 30, 50 20, 48 10 M50 48 C58 34, 64 24, 62 14"
                  fill="none" stroke="{INK}" stroke-width="6.2" stroke-linecap="round"/>
            <path d="M26 48 C18 34, 12 24, 14 14 M32 46 C28 30, 26 20, 28 10 M38 46 C38 28, 38 18, 38 8 M44 46 C48 30, 50 20, 48 10 M50 48 C58 34, 64 24, 62 14"
                  fill="none" stroke="#FF9EC4" stroke-width="3.2" stroke-linecap="round"/>
            <circle cx="14" cy="13" r="3" fill="#FFF2DC"/><circle cx="28" cy="9" r="3" fill="#FFF2DC"/><circle cx="38" cy="7" r="3" fill="#FFF2DC"/><circle cx="48" cy="9" r="3" fill="#FFF2DC"/><circle cx="62" cy="13" r="3" fill="#FFF2DC"/>""",
            76, 74,
        ),
        0.50, 0.95,
    )
    sprites["sea_anemone_teal"] = (
        svg_to_pil(
            f"""<path d="M22 68 L26 46 L50 46 L54 68 Z" fill="#2A7C9E" stroke="{INK}" stroke-width="2.4"/>
            <path d="M26 48 C18 34, 12 24, 14 14 M34 46 C30 28, 30 18, 32 8 M42 46 C46 28, 46 18, 44 8 M50 48 C58 34, 64 24, 62 14"
                  fill="none" stroke="{INK}" stroke-width="6.2" stroke-linecap="round"/>
            <path d="M26 48 C18 34, 12 24, 14 14 M34 46 C30 28, 30 18, 32 8 M42 46 C46 28, 46 18, 44 8 M50 48 C58 34, 64 24, 62 14"
                  fill="none" stroke="#6CF2E8" stroke-width="3.2" stroke-linecap="round"/>
            <circle cx="14" cy="13" r="3" fill="#ECFFF8"/><circle cx="32" cy="7" r="3" fill="#ECFFF8"/><circle cx="44" cy="7" r="3" fill="#ECFFF8"/><circle cx="62" cy="13" r="3" fill="#ECFFF8"/>""",
            76, 74,
        ),
        0.50, 0.95,
    )
    sprites["kelp_ribbon"] = (
        svg_to_pil(
            f"""<path d="M30 144 C18 118, 42 94, 24 68 C12 48, 34 28, 28 8 C38 26, 20 48, 34 72 C48 96, 26 120, 32 144 Z"
                  fill="#44C2AC" stroke="{INK}" stroke-width="2.3" stroke-linejoin="round"/>""",
            58, 150,
        ),
        0.50, 0.96,
    )
    sprites["conch_shell"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("cn", "0%", "0%", "100%", "100%", [(0, "#FFF0D4", 1), (1, "#EC9886", 1)])}</defs>
            <path d="M12 42 C10 26, 24 14, 44 16 C58 18, 68 28, 64 42 C52 48, 24 48, 12 42 Z" fill="url(#cn)" stroke="{INK}" stroke-width="2.4"/>
            <path d="M24 22 L32 44 M38 18 L44 45 M52 22 L54 43" stroke="{INK}" stroke-width="1.8" opacity="0.6"/>""",
            76, 56,
        ),
        0.50, 0.90,
    )
    star_pts = " ".join(
        f"{28 + math.cos(i * math.pi / 5.0 - math.pi / 2.0) * (22 if i % 2 == 0 else 9):.1f},{28 + math.sin(i * math.pi / 5.0 - math.pi / 2.0) * (22 if i % 2 == 0 else 9):.1f}"
        for i in range(10)
    )
    sprites["starfish_coral"] = (
        svg_to_pil(
            f"""<polygon points="{star_pts}" fill="#FF8A7A" stroke="{INK}" stroke-width="2.3" stroke-linejoin="round"/>
            <circle cx="28" cy="28" r="3" fill="#FFF2DC"/>""",
            56, 56,
        ),
        0.50, 0.72,
    )
    sprites["starfish_gold"] = (
        svg_to_pil(
            f"""<polygon points="{star_pts}" fill="#FFD264" stroke="{INK}" stroke-width="2.3" stroke-linejoin="round"/>
            <circle cx="28" cy="28" r="3" fill="#FFFDF0"/>""",
            56, 56,
        ),
        0.50, 0.72,
    )
    sprites["pearl_oyster"] = (
        svg_to_pil(
            f"""<path d="M10 62 C12 36, 32 34, 74 44 C68 62, 34 68, 10 62 Z" fill="#B284B4" stroke="{INK}" stroke-width="2.5"/>
            <path d="M12 52 C10 24, 30 10, 56 14 C72 18, 76 30, 70 40 C50 32, 28 36, 12 52 Z" fill="#FBE8D2" stroke="{INK}" stroke-width="2.5"/>
            <circle cx="44" cy="40" r="9" fill="#FFFDF4" stroke="{INK}" stroke-width="2.0"/>""",
            84, 72,
        ),
        0.50, 0.90,
    )
    sprites["anchor_relic"] = (
        svg_to_pil(
            f"""<path d="M40 12 L40 72 M26 26 L54 26 M16 54 C20 72, 60 72, 64 54" fill="none" stroke="{INK}" stroke-width="7.0" stroke-linecap="round"/>
            <path d="M40 12 L40 72 M26 26 L54 26 M16 54 C20 72, 60 72, 64 54" fill="none" stroke="#8C90AC" stroke-width="3.6" stroke-linecap="round"/>
            <circle cx="40" cy="12" r="6" fill="none" stroke="{INK}" stroke-width="2.6"/>""",
            80, 84,
        ),
        0.50, 0.94,
    )
    sprites["fish_b"] = (
        svg_to_pil(
            f"""<path d="M16 14 C28 6, 44 8, 52 14 C44 20, 28 22, 16 14 L6 20 L10 14 L6 8 Z"
                  fill="#8CE8FA" stroke="{INK}" stroke-width="1.9" stroke-linejoin="round"/>
            <circle cx="44" cy="13" r="1.5" fill="{INK}"/>""",
            58, 28,
        ),
        0.50, 0.50,
    )
    sprites["fish_koi"] = (
        svg_to_pil(
            f"""<path d="M14 16 C26 6, 42 8, 48 16 C42 24, 26 26, 14 16 L6 22 L8 16 L6 10 Z"
                  fill="#FFF8EC" stroke="{INK}" stroke-width="2.0" stroke-linejoin="round"/>
            <circle cx="30" cy="14" r="5" fill="#FF7C58"/><circle cx="41" cy="15" r="1.6" fill="{INK}"/>""",
            54, 32,
        ),
        0.50, 0.50,
    )
    sprites["seahorse"] = (
        svg_to_pil(
            f"""<path d="M24 12 C32 10, 36 18, 30 26 C26 32, 34 40, 26 48 C20 52, 16 46, 20 42"
                  fill="none" stroke="{INK}" stroke-width="7.0" stroke-linecap="round"/>
            <path d="M24 12 C32 10, 36 18, 30 26 C26 32, 34 40, 26 48 C20 52, 16 46, 20 42"
                  fill="none" stroke="#FFC468" stroke-width="3.8" stroke-linecap="round"/>
            <circle cx="28" cy="15" r="1.6" fill="{INK}"/>""",
            44, 58,
        ),
        0.50, 0.50,
    )
    sprites["fg_kelp"] = (
        svg_to_pil(
            f"""<path d="M40 216 C24 166, 56 122, 34 74 C20 46, 42 18, 46 6 C54 30, 34 54, 48 86 C62 122, 38 172, 46 216 Z"
                  fill="#120B26"/>""",
            84, 222,
        ),
        0.50, 0.98,
    )

    # 31. Alpine / Crystal / Starlight Spire (+11)
    sprites["pine_sapling"] = (
        svg_to_pil(
            f"""<rect x="33" y="84" width="10" height="24" rx="3" fill="#5A405C" stroke="{INK}" stroke-width="2.2"/>
            <path d="M38 12 L64 56 C52 60, 44 60, 38 60 C32 60, 24 60, 12 56 Z" fill="#3B5D9E" stroke="{INK}" stroke-width="2.4"/>
            <path d="M38 12 L52 34 C46 37, 42 32, 38 35 C34 32, 30 37, 24 34 Z" fill="#F2F8FF" stroke="{INK}" stroke-width="1.8"/>
            <path d="M38 38 L68 88 C54 92, 44 92, 38 92 C32 92, 22 92, 8 88 Z" fill="#2E4A84" stroke="{INK}" stroke-width="2.4"/>""",
            76, 114,
        ),
        0.50, 0.96,
    )
    sprites["frost_fern"] = (
        svg_to_pil(
            f"""<path d="M36 96 C34 68, 38 38, 44 12" fill="none" stroke="{INK}" stroke-width="3.0" stroke-linecap="round"/>
            <path d="M36 78 C22 72, 14 62, 16 54 C24 58, 32 66, 36 72 Z" fill="#B8ECFA" stroke="{INK}" stroke-width="1.9"/>
            <path d="M37 64 C52 58, 60 48, 58 40 C50 44, 42 52, 37 58 Z" fill="#DCF8FF" stroke="{INK}" stroke-width="1.9"/>
            <path d="M39 42 C26 36, 20 28, 22 20 C30 24, 35 32, 39 36 Z" fill="#8CD4F4" stroke="{INK}" stroke-width="1.9"/>""",
            72, 102,
        ),
        0.50, 0.95,
    )
    sprites["crystal_amethyst"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("cam", "0%", "0%", "0%", "100%", [(0, "#F2DCFF", 1), (0.6, "#B282F6", 0.94), (1, "#6240B2", 0.98)])}</defs>
            <polygon points="18,98 14,50 28,26 42,50 36,98" fill="url(#cam)" stroke="{INK}" stroke-width="2.3" stroke-linejoin="round"/>
            <polygon points="36,98 34,36 50,8 66,38 58,98" fill="url(#cam)" stroke="{INK}" stroke-width="2.5" stroke-linejoin="round"/>
            <line x1="49" y1="16" x2="45" y2="78" stroke="#FFFFFF" stroke-width="2.2" opacity="0.65" stroke-linecap="round"/>""",
            80, 104,
        ),
        0.50, 0.96,
    )
    sprites["crystal_gold"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("cgd", "0%", "0%", "0%", "100%", [(0, "#FFF8D2", 1), (0.6, "#FFD25A", 0.95), (1, "#D68238", 0.98)])}</defs>
            <polygon points="18,84 14,44 28,24 40,46 34,84" fill="url(#cgd)" stroke="{INK}" stroke-width="2.3" stroke-linejoin="round"/>
            <polygon points="34,84 34,32 48,10 62,34 54,84" fill="url(#cgd)" stroke="{INK}" stroke-width="2.5" stroke-linejoin="round"/>
            <line x1="47" y1="18" x2="44" y2="66" stroke="#FFFFFF" stroke-width="2.0" opacity="0.7" stroke-linecap="round"/>""",
            76, 90,
        ),
        0.50, 0.96,
    )
    sprites["crystal_arch"] = (
        svg_to_pil(
            f"""<polygon points="16,134 22,56 48,14 78,14 104,56 110,134 84,134 80,62 63,40 46,62 42,134"
                  fill="#9AE6FA" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>
            <path d="M48 14 L63 40 L78 14" fill="none" stroke="#FFFFFF" stroke-width="2.4" opacity="0.65"/>""",
            126, 140,
        ),
        0.50, 0.97,
    )
    sprites["snow_mound"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("snm", "0%", "0%", "0%", "100%", [(0, "#FFFFFF", 1), (1, "#C6DCF8", 1)])}</defs>
            <path d="M10 48 C18 22, 42 14, 62 18 C82 22, 98 32, 106 48 Z" fill="url(#snm)" stroke="{INK}" stroke-width="2.4"/>""",
            116, 54,
        ),
        0.50, 0.92,
    )
    sprites["snow_lantern"] = (
        svg_to_pil(
            f"""<rect x="34" y="62" width="16" height="44" rx="4" fill="#8C94BE" stroke="{INK}" stroke-width="2.4"/>
            <rect x="26" y="34" width="32" height="30" rx="6" fill="#FFE68C" stroke="{INK}" stroke-width="2.4"/>
            <path d="M14 38 L42 14 L70 38 Z" fill="#F2F8FF" stroke="{INK}" stroke-width="2.5" stroke-linejoin="round"/>""",
            84, 112,
        ),
        0.50, 0.96,
    )
    sprites["ice_pillar"] = (
        svg_to_pil(
            f"""<polygon points="20,134 24,22 38,10 52,22 56,134" fill="#A6EAFA" stroke="{INK}" stroke-width="2.6" stroke-linejoin="round"/>
            <line x1="36" y1="18" x2="34" y2="122" stroke="#FFFFFF" stroke-width="2.4" opacity="0.72"/>""",
            76, 140,
        ),
        0.50, 0.97,
    )
    sprites["aurora_flower"] = (
        svg_to_pil(
            f"""<path d="M32 76 L32 34" stroke="{INK}" stroke-width="2.5" stroke-linecap="round"/>
            <path d="M32 36 C16 30, 12 16, 22 10 C28 16, 30 26, 32 34 Z" fill="#7BF0C8" stroke="{INK}" stroke-width="2.0"/>
            <path d="M32 36 C48 30, 52 16, 42 10 C36 16, 34 26, 32 34 Z" fill="#9E8CF6" stroke="{INK}" stroke-width="2.0"/>
            <circle cx="32" cy="24" r="5" fill="#FFF8CE" stroke="{INK}" stroke-width="1.8"/>""",
            64, 82,
        ),
        0.50, 0.95,
    )
    sprites["frost_grass"] = (
        svg_to_pil(
            f"""<path d="M22 58 C18 40, 12 24, 10 10 C16 22, 22 38, 24 58 Z" fill="#B2E4FA" stroke="{INK}" stroke-width="1.9"/>
            <path d="M26 58 C26 36, 28 20, 32 6 C32 22, 30 38, 28 58 Z" fill="#E6F6FF" stroke="{INK}" stroke-width="1.9"/>
            <path d="M30 58 C36 42, 42 28, 48 18 C42 32, 36 44, 32 58 Z" fill="#8CC4EA" stroke="{INK}" stroke-width="1.9"/>""",
            58, 64,
        ),
        0.48, 0.95,
    )
    sprites["fg_pine_bough"] = (
        svg_to_pil(
            f"""<path d="M6 12 L156 12 L148 56 L124 38 L104 68 L84 44 L56 76 L34 46 L10 62 Z" fill="#151030"/>""",
            162, 84,
        ),
        0.50, 0.08,
    )

    # 32. Environmental Architecture, Ruins & Shrines (+10)
    sprites["broken_pillar"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("bp", "0%", "0%", "0%", "100%", [(0, "#ACA4CE", 1), (1, "#5E5686", 1)])}</defs>
            <path d="M24 128 L26 38 L44 26 L62 42 L66 128 Z" fill="url(#bp)" stroke="{INK}" stroke-width="2.6" stroke-linejoin="round"/>
            <path d="M30 56 L58 52 M28 90 L60 86" stroke="{INK}" stroke-width="2.0" opacity="0.5"/>
            <path d="M24 44 C32 32, 48 30, 56 38 C46 42, 36 40, 24 44 Z" fill="#77D488" stroke="{INK}" stroke-width="1.9"/>""",
            90, 134,
        ),
        0.50, 0.96,
    )
    sprites["moss_column"] = (
        svg_to_pil(
            f"""<rect x="26" y="16" width="34" height="148" rx="4" fill="#8C84B4" stroke="{INK}" stroke-width="2.8"/>
            <rect x="18" y="10" width="50" height="16" rx="4" fill="#A69ED0" stroke="{INK}" stroke-width="2.4"/>
            <path d="M24 26 C36 22, 48 26, 60 22 C54 34, 42 30, 32 36 Z" fill="#78D486" stroke="{INK}" stroke-width="2.0"/>""",
            86, 170,
        ),
        0.50, 0.97,
    )
    sprites["shrine_pedestal"] = (
        svg_to_pil(
            f"""<path d="M18 74 L24 38 L76 38 L82 74 Z" fill="#7E76A8" stroke="{INK}" stroke-width="2.6"/>
            <rect x="14" y="28" width="72" height="14" rx="5" fill="#B2AAD8" stroke="{INK}" stroke-width="2.4"/>""",
            100, 80,
        ),
        0.50, 0.95,
    )
    sprites["shrine_beacon_off"] = (
        svg_to_pil(
            f"""<path d="M34 148 L42 62 L78 62 L86 148 Z" fill="#746C9E" stroke="{INK}" stroke-width="2.8"/>
            <circle cx="60" cy="44" r="22" fill="#463E70" stroke="{INK}" stroke-width="2.8"/>
            <circle cx="60" cy="44" r="9" fill="#9E94CE"/>""",
            120, 156,
        ),
        0.50, 0.96,
    )
    sprites["shrine_beacon_on"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("sb_on", "50%", "30%", "50%", [(0, "#FFFFFF", 0.98), (0.5, "#FFE480", 0.55), (1, "#FF9A48", 0.0)])}</defs>
            <circle cx="60" cy="44" r="54" fill="url(#sb_on)"/>
            <path d="M34 148 L42 62 L78 62 L86 148 Z" fill="#8C84B8" stroke="{INK}" stroke-width="2.8"/>
            <circle cx="60" cy="44" r="22" fill="#FFE680" stroke="{INK}" stroke-width="2.8"/>
            <circle cx="60" cy="44" r="10" fill="#FFFDF4"/>""",
            120, 156,
        ),
        0.50, 0.96,
    )
    sprites["stepping_stone"] = (
        svg_to_pil(
            f"""<path d="M10 34 C12 20, 28 14, 46 14 C64 14, 80 20, 82 34 Z" fill="#9C94C4" stroke="{INK}" stroke-width="2.5"/>
            <path d="M28 24 L64 24" stroke="#E4DCFA" stroke-width="2.0" opacity="0.7" stroke-linecap="round"/>""",
            92, 42,
        ),
        0.50, 0.90,
    )
    sprites["ruin_obelisk"] = (
        svg_to_pil(
            f"""<polygon points="24,142 30,28 44,10 58,28 64,142" fill="#7D75A6" stroke="{INK}" stroke-width="2.6" stroke-linejoin="round"/>
            <circle cx="44" cy="44" r="6" fill="#78F0E4" stroke="{INK}" stroke-width="1.8"/>
            <path d="M44 62 L44 114" stroke="#A6ECE6" stroke-width="2.2" opacity="0.6" stroke-dasharray="6 6"/>""",
            88, 148,
        ),
        0.50, 0.97,
    )
    sprites["rope_lantern"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("rl", "50%", "64%", "42%", [(0, "#FFF6B8", 0.95), (0.6, "#FFB858", 0.35), (1, "#FF7840", 0)])}</defs>
            <circle cx="32" cy="56" r="28" fill="url(#rl)"/>
            <line x1="32" y1="4" x2="32" y2="38" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <rect x="22" y="38" width="20" height="28" rx="6" fill="#FFE688" stroke="{INK}" stroke-width="2.4"/>""",
            64, 90,
        ),
        0.50, 0.04,
    )
    sprites["wind_chime"] = (
        svg_to_pil(
            f"""<path d="M14 14 Q32 8 50 14" fill="none" stroke="{INK}" stroke-width="3.4" stroke-linecap="round"/>
            <rect x="18" y="18" width="5" height="36" rx="2" fill="#A6ECE4" stroke="{INK}" stroke-width="1.6"/>
            <rect x="29" y="18" width="5" height="46" rx="2" fill="#FFF0C4" stroke="{INK}" stroke-width="1.6"/>
            <rect x="40" y="18" width="5" height="32" rx="2" fill="#C4B6FA" stroke="{INK}" stroke-width="1.6"/>""",
            64, 72,
        ),
        0.50, 0.12,
    )
    sprites["wood_bridge_post"] = (
        svg_to_pil(
            f"""<rect x="20" y="20" width="16" height="72" rx="4" fill="#7D5A66" stroke="{INK}" stroke-width="2.4"/>
            <path d="M18 22 C24 14, 34 14, 38 22 Z" fill="#82D68C" stroke="{INK}" stroke-width="2.0"/>""",
            56, 98,
        ),
        0.50, 0.95,
    )

    # 33. Interactive Entities, Pickups & Mechanics (+8)
    sprites["glimmer_prism"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("gp", "50%", "50%", "50%", [(0, "#FFFFFF", 0.96), (0.45, "#FFA4EC", 0.55), (1, "#74E6FA", 0)])}</defs>
            <circle cx="32" cy="32" r="28" fill="url(#gp)"/>
            <polygon points="32,8 48,32 32,56 16,32" fill="#FFFDF6" stroke="{INK}" stroke-width="2.3" stroke-linejoin="round"/>
            <polygon points="32,14 42,32 32,50 22,32" fill="#FFD874"/>""",
            64, 64,
        ),
        0.50, 0.50,
    )
    sprites["glimmer_sun"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("gs", "50%", "50%", "50%", [(0, "#FFFFFF", 0.95), (0.5, "#FFE066", 0.5), (1, "#FF9A38", 0)])}</defs>
            <circle cx="28" cy="28" r="24" fill="url(#gs)"/>
            <path d="M28 8 C31 21, 35 25, 48 28 C35 31, 31 35, 28 48 C25 35, 21 31, 8 28 C21 25, 25 21, 28 8 Z"
                  fill="#FFF8C8" stroke="{INK}" stroke-width="2.0" stroke-linejoin="round"/>""",
            56, 56,
        ),
        0.50, 0.50,
    )
    sprites["jelly_emerald"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("jbe", "50%", "35%", "60%", [(0, "#ECFFF8", 0.95), (0.6, "#6AF2CE", 0.85), (1, "#389EB8", 0.9)])}</defs>
            <path d="M36 62 C32 78, 40 90, 34 104 M56 64 C58 80, 52 92, 58 106 M76 62 C80 78, 72 90, 78 104"
                  fill="none" stroke="#76F0D8" stroke-width="3.2" stroke-linecap="round"/>
            <path d="M16 56 C16 24, 36 12, 56 12 C76 12, 96 24, 96 56 C84 62, 72 56, 64 60 C56 64, 48 56, 40 60 C32 64, 24 60, 16 56 Z"
                  fill="url(#jbe)" stroke="{INK}" stroke-width="2.8" stroke-linejoin="round"/>""",
            112, 112,
        ),
        0.50, 0.52,
    )
    sprites["bouncecap_gold"] = (
        svg_to_pil(
            f"""<defs>{defs_grad("capg", "0%", "0%", "0%", "100%", [(0, "#FFF08A", 1), (0.6, "#FFA848", 1), (1, "#D66038", 1)])}</defs>
            <path d="M52 104 C50 86, 52 68, 54 54 L74 54 C76 68, 78 86, 76 104 Z" fill="#FFF2DA" stroke="{INK}" stroke-width="2.8"/>
            <ellipse cx="64" cy="56" rx="46" ry="13" fill="#E8CA9E" stroke="{INK}" stroke-width="2.6"/>
            <path d="M14 54 C14 22, 38 10, 64 10 C90 10, 114 22, 114 54 C96 47, 32 47, 14 54 Z"
                  fill="url(#capg)" stroke="{INK}" stroke-width="3" stroke-linejoin="round"/>
            <circle cx="44" cy="28" r="6.5" fill="#FFFDF4"/><circle cx="78" cy="26" r="5.5" fill="#FFFDF4"/>""",
            128, 112,
        ),
        0.50, 0.93,
    )
    sprites["prickle_thorns"] = (
        svg_to_pil(
            f"""<path d="M10 42 C24 28, 56 28, 70 42" fill="none" stroke="{INK}" stroke-width="5.5" stroke-linecap="round"/>
            <path d="M18 36 L14 22 L24 32 M38 30 L40 14 L46 30 M58 34 L66 20 L64 36" fill="#A63C74" stroke="{INK}" stroke-width="2.0" stroke-linejoin="round"/>""",
            80, 48,
        ),
        0.50, 0.90,
    )
    sprites["wind_totem"] = (
        svg_to_pil(
            f"""<path d="M24 108 L28 24 C30 14, 54 14, 56 24 L60 108 Z" fill="#9098C8" stroke="{INK}" stroke-width="2.6"/>
            <path d="M36 42 C44 36, 50 44, 44 50 C38 54, 34 48, 38 44" fill="none" stroke="#E0FAFF" stroke-width="2.6" stroke-linecap="round"/>
            <path d="M36 68 C44 62, 50 70, 44 76" fill="none" stroke="#E0FAFF" stroke-width="2.4" stroke-linecap="round"/>""",
            84, 114,
        ),
        0.50, 0.96,
    )
    sprites["shield_dew"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("sdw", "50%", "50%", "50%", [(0, "#FFFFFF", 0.95), (0.55, "#7CEEFF", 0.55), (1, "#5298F0", 0)])}</defs>
            <circle cx="32" cy="32" r="28" fill="url(#sdw)"/>
            <circle cx="32" cy="32" r="18" fill="#A6F6FF" fill-opacity="0.72" stroke="{INK}" stroke-width="2.4"/>
            <path d="M23 24 C27 18, 36 18, 40 22" fill="none" stroke="#FFFFFF" stroke-width="2.8" stroke-linecap="round"/>""",
            64, 64,
        ),
        0.50, 0.50,
    )
    sprites["star_relic"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("srl", "50%", "50%", "50%", [(0, "#FFFDF2", 0.98), (0.5, "#FFD264", 0.5), (1, "#C882FA", 0)])}</defs>
            <circle cx="36" cy="36" r="32" fill="url(#srl)"/>
            <path d="M36 10 L43 27 L62 29 L47 41 L52 60 L36 49 L20 60 L25 41 L10 29 L29 27 Z"
                  fill="#FFE680" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>""",
            72, 72,
        ),
        0.50, 0.50,
    )

    # 34. Ambient Creatures, FX & Expressive UI/HUD (+11 -> Total 110+ sprites!)
    sprites["butterfly_gold"] = (
        svg_to_pil(
            f"""<path d="M24 22 C12 8, 4 14, 8 24 C10 30, 18 28, 24 24 Z" fill="#FFD86B" stroke="{INK}" stroke-width="1.8"/>
            <path d="M24 22 C36 8, 44 14, 40 24 C38 30, 30 28, 24 24 Z" fill="#FFB258" stroke="{INK}" stroke-width="1.8"/>
            <ellipse cx="24" cy="23" rx="2.2" ry="6" fill="{INK}"/>""",
            48, 38,
        ),
        0.50, 0.50,
    )
    sprites["butterfly_blue"] = (
        svg_to_pil(
            f"""<path d="M24 22 C12 8, 4 14, 8 24 C10 30, 18 28, 24 24 Z" fill="#82E6FA" stroke="{INK}" stroke-width="1.8"/>
            <path d="M24 22 C36 8, 44 14, 40 24 C38 30, 30 28, 24 24 Z" fill="#A696FA" stroke="{INK}" stroke-width="1.8"/>
            <ellipse cx="24" cy="23" rx="2.2" ry="6" fill="{INK}"/>""",
            48, 38,
        ),
        0.50, 0.50,
    )
    sprites["firefly_sprite"] = (
        svg_to_pil(
            f"""<defs>{defs_rad("ff", "50%", "50%", "50%", [(0, "#FFFCE0", 1), (0.45, "#FFE266", 0.55), (1, "#FFB238", 0)])}</defs>
            <circle cx="20" cy="20" r="18" fill="url(#ff)"/>
            <circle cx="20" cy="20" r="4.2" fill="#FFFDF0" stroke="{INK}" stroke-width="1.4"/>""",
            40, 40,
        ),
        0.50, 0.50,
    )
    sprites["dragonfly"] = (
        svg_to_pil(
            f"""<ellipse cx="24" cy="18" rx="12" ry="4" fill="#C4F8FF" stroke="{INK}" stroke-width="1.5"/>
            <ellipse cx="26" cy="24" rx="10" ry="3.5" fill="#C4F8FF" stroke="{INK}" stroke-width="1.5"/>
            <path d="M12 22 L40 22" stroke="#46B8B0" stroke-width="4.0" stroke-linecap="round"/>
            <path d="M12 22 L40 22" stroke="{INK}" stroke-width="1.6" stroke-linecap="round"/>""",
            48, 36,
        ),
        0.50, 0.50,
    )
    sprites["bird_silhouette"] = (
        svg_to_pil(
            f"""<path d="M6 22 C16 10, 24 14, 28 20 C32 14, 40 10, 50 22 C40 16, 32 20, 28 24 C24 20, 16 16, 6 22 Z" fill="#2A2048"/>""",
            56, 32,
        ),
        0.50, 0.50,
    )
    sprites["ring_halo"] = (
        svg_to_pil(
            f"""<circle cx="48" cy="48" r="38" fill="none" stroke="#FFFFFF" stroke-width="5.5" opacity="0.9"/>
            <circle cx="48" cy="48" r="32" fill="none" stroke="#FFE89E" stroke-width="2.2" opacity="0.6"/>""",
            96, 96,
        ),
        0.50, 0.50,
    )
    sprites["spark_star"] = (
        svg_to_pil(
            f"""<path d="M18 2 L22 14 L34 18 L22 22 L18 34 L14 22 L2 18 L14 14 Z" fill="#FFFFFF"/>""",
            36, 36,
        ),
        0.50, 0.50,
    )
    sprites["eye_happy"] = (
        svg_to_pil(
            f"""<path d="M7 20 Q16 10 25 20" fill="none" stroke="{INK}" stroke-width="3.6" stroke-linecap="round"/>""",
            32, 32,
        ),
        0.50, 0.50,
    )
    sprites["hud_shield"] = (
        svg_to_pil(
            f"""<path d="M22 6 C32 10, 36 16, 35 26 C33 34, 22 40, 22 40 C22 40, 11 34, 9 26 C8 16, 12 10, 22 6 Z"
                  fill="#88F0FF" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>
            <path d="M18 16 L26 16" stroke="#FFFFFF" stroke-width="2.4" stroke-linecap="round"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )
    sprites["hud_distance"] = (
        svg_to_pil(
            f"""<circle cx="22" cy="22" r="15" fill="#FBE8BE" stroke="{INK}" stroke-width="2.4"/>
            <polygon points="22,10 27,22 22,34 17,22" fill="#EB6E5B" stroke="{INK}" stroke-width="1.8"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )
    sprites["icon_flutter"] = (
        svg_to_pil(
            f"""<path d="M8 22 C14 12, 20 14, 22 22 C24 14, 30 12, 36 22" fill="none" stroke="{INK}" stroke-width="2.8" stroke-linecap="round"/>
            <path d="M22 30 L22 14 M16 20 L22 14 L28 20" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>""",
            44, 44,
        ),
        0.50, 0.50,
    )

    # Extra biome micro-flora variants so fields never look stamped (+12 -> 108+ total!)
    sprites["tall_grass_tuft"] = (
        svg_to_pil(
            f"""<path d="M14 58 C12 40, 8 24, 6 12 C12 24, 16 40, 18 58 Z" fill="#5CC486" stroke="{INK}" stroke-width="1.8"/>
            <path d="M22 58 C22 38, 24 20, 28 8 C26 22, 26 40, 25 58 Z" fill="#8EE27E" stroke="{INK}" stroke-width="1.8"/>
            <path d="M30 58 C34 42, 40 28, 46 18 C40 30, 34 44, 32 58 Z" fill="#46A684" stroke="{INK}" stroke-width="1.8"/>""",
            52, 62,
        ),
        0.50, 0.95,
    )
    sprites["pebble_cluster"] = (
        svg_to_pil(
            f"""<ellipse cx="22" cy="24" rx="14" ry="9" fill="#8C86AE" stroke="{INK}" stroke-width="2.2"/>
            <ellipse cx="42" cy="26" rx="10" ry="7" fill="#6E6892" stroke="{INK}" stroke-width="2.2"/>
            <ellipse cx="32" cy="18" rx="8" ry="5" fill="#AAA4CC" stroke="{INK}" stroke-width="2.0"/>""",
            60, 38,
        ),
        0.50, 0.88,
    )
    sprites["sprout_twin"] = (
        svg_to_pil(
            f"""<path d="M24 44 C24 30, 24 22, 24 16" fill="none" stroke="{INK}" stroke-width="2.4" stroke-linecap="round"/>
            <path d="M24 24 C14 22, 8 14, 12 10 C18 10, 22 16, 24 22 Z" fill="#A6EA84" stroke="{INK}" stroke-width="1.9"/>
            <path d="M24 24 C34 22, 40 14, 36 10 C30 10, 26 16, 24 22 Z" fill="#77D48E" stroke="{INK}" stroke-width="1.9"/>""",
            48, 48,
        ),
        0.50, 0.94,
    )
    sprites["sun_reed"] = (
        svg_to_pil(
            f"""<path d="M24 114 C22 80, 26 46, 24 18" fill="none" stroke="{INK}" stroke-width="2.8" stroke-linecap="round"/>
            <ellipse cx="24" cy="18" rx="6" ry="12" fill="#FFE078" stroke="{INK}" stroke-width="2.0"/>
            <path d="M23 74 C14 66, 10 54, 14 44 C18 52, 22 62, 23 70 Z" fill="#67C78C" stroke="{INK}" stroke-width="1.9"/>""",
            48, 120,
        ),
        0.50, 0.96,
    )
    sprites["coral_plate"] = (
        svg_to_pil(
            f"""<path d="M12 42 C10 26, 24 16, 44 16 C64 16, 78 26, 76 42 C60 48, 28 48, 12 42 Z" fill="#FF9C88" stroke="{INK}" stroke-width="2.4"/>
            <path d="M22 36 C28 24, 48 22, 62 32" fill="none" stroke="#FFE2D4" stroke-width="2.2" stroke-linecap="round"/>""",
            88, 56,
        ),
        0.50, 0.90,
    )
    sprites["sea_sponge"] = (
        svg_to_pil(
            f"""<rect x="20" y="16" width="24" height="54" rx="10" fill="#F2C864" stroke="{INK}" stroke-width="2.4"/>
            <circle cx="28" cy="30" r="3" fill="#B87E38"/><circle cx="36" cy="44" r="3.5" fill="#B87E38"/><circle cx="28" cy="54" r="2.5" fill="#B87E38"/>""",
            64, 76,
        ),
        0.50, 0.94,
    )
    sprites["ice_shard_small"] = (
        svg_to_pil(
            f"""<polygon points="14,56 18,16 28,6 38,18 42,56" fill="#C4F4FF" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>""",
            56, 60,
        ),
        0.50, 0.95,
    )
    sprites["snow_fern"] = (
        svg_to_pil(
            f"""<path d="M30 82 C28 56, 32 32, 36 12" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <path d="M30 62 C18 58, 12 48, 14 42 C22 46, 28 54, 30 58 Z" fill="#D8F0FF" stroke="{INK}" stroke-width="1.9"/>
            <path d="M32 46 C44 42, 50 32, 48 26 C40 30, 34 38, 32 42 Z" fill="#B0DAF8" stroke="{INK}" stroke-width="1.9"/>""",
            62, 88,
        ),
        0.50, 0.95,
    )
    sprites["ruin_tablet"] = (
        svg_to_pil(
            f"""<rect x="16" y="12" width="44" height="64" rx="8" fill="#8C84B4" stroke="{INK}" stroke-width="2.6"/>
            <path d="M26 28 L50 28 M26 42 L44 42 M26 56 L50 56" stroke="#DCD4F4" stroke-width="2.2" stroke-linecap="round"/>""",
            76, 82,
        ),
        0.50, 0.95,
    )
    sprites["amber_gem_flora"] = (
        svg_to_pil(
            f"""<path d="M32 76 C30 58, 34 44, 32 28" fill="none" stroke="{INK}" stroke-width="2.6" stroke-linecap="round"/>
            <polygon points="32,12 42,26 32,38 22,26" fill="#FFB258" stroke="{INK}" stroke-width="2.2"/>""",
            64, 82,
        ),
        0.50, 0.95,
    )
    sprites["moon_fern"] = (
        svg_to_pil(
            f"""<path d="M32 96 C28 66, 34 38, 42 14" fill="none" stroke="{INK}" stroke-width="2.8" stroke-linecap="round"/>
            <path d="M32 72 C18 66, 12 56, 16 48 C24 52, 30 60, 32 68 Z" fill="#B6A4F8" stroke="{INK}" stroke-width="1.9"/>
            <path d="M34 52 C48 46, 54 36, 50 28 C42 32, 36 40, 34 48 Z" fill="#D8CEFF" stroke="{INK}" stroke-width="1.9"/>""",
            66, 102,
        ),
        0.50, 0.95,
    )
    sprites["dawn_petal_cluster"] = (
        svg_to_pil(
            f"""<circle cx="22" cy="30" r="8" fill="#FFC4D8" stroke="{INK}" stroke-width="1.9"/>
            <circle cx="38" cy="28" r="8" fill="#FFE690" stroke="{INK}" stroke-width="1.9"/>
            <circle cx="30" cy="18" r="8" fill="#FFA8C4" stroke="{INK}" stroke-width="1.9"/>""",
            60, 46,
        ),
        0.50, 0.90,
    )

    return sprites


def pack_atlas(sprites: dict):
    W, H = 2048, 2048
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

    # Premultiply alpha with accurate rounding so GPU filtering & ASTC blocks have zero fringe artifacts
    px = atlas.load()
    for py in range(H):
        for px_i in range(W):
            r, g, b, a = px[px_i, py]
            if a == 0:
                px[px_i, py] = (0, 0, 0, 0)
            elif a < 255:
                f = a / 255.0
                px[px_i, py] = (int(r * f + 0.5), int(g * f + 0.5), int(b * f + 0.5), a)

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


def compress_ktx2():
    """Compress textures into hardware-native ASTC KTX2 with full mipmap pyramids for mobile."""
    import shutil
    if not shutil.which("ktx"):
        print("ktx CLI not found, skipping KTX2 ASTC compression")
        return
    specs = [
        ("atlas.png", "atlas.ktx2", "ASTC_4x4_UNORM_BLOCK", "thorough", True),
        ("font.png",  "font.ktx2",  "ASTC_4x4_UNORM_BLOCK", "thorough", True),
        ("paper.png", "paper.ktx2", "ASTC_6x6_UNORM_BLOCK", "medium", True),
        ("marks.png", "marks.ktx2", "ASTC_6x6_UNORM_BLOCK", "medium", True),
    ]
    for src_name, dst_name, fmt, qual, gen_mips in specs:
        src = os.path.join(OUT_DIR, src_name)
        dst = os.path.join(OUT_DIR, dst_name)
        cmd = [
            "ktx", "create",
            "--format", fmt,
            "--assign-tf", "linear",
            "--astc-quality", qual,
        ]
        if gen_mips:
            cmd += ["--generate-mipmap", "--mipmap-filter", "tent"]
        cmd += [src, dst]
        subprocess.run(cmd, check=True)
        sz_kb = os.path.getsize(dst) / 1024.0
        png_kb = os.path.getsize(src) / 1024.0
        print(f"Compressed {dst_name} ({fmt}, mips={gen_mips}): {sz_kb:.1f} KB (PNG {png_kb:.1f} KB)")


if __name__ == "__main__":
    import sys
    sprites = build_sprites()
    pack_atlas(sprites)
    build_paper()
    build_marks()
    build_font()
    if "--no-ktx" not in sys.argv:
        compress_ktx2()
