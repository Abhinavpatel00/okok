# Dawnlings — Art Bible

## 1. Visual Theme
**"Nocturne Botanical Diorama: From Inked Slumber to Luminous Dawn"**

Dawnlings marries the expressive ink-silhouette clarity of *Hollow Knight*, the poetic watercolor color-awakening of *GRIS*, the tactile cut-paper charm of *Night in the Woods*, and the focused bioluminescent storytelling of *Ori and the Blind Forest*.

The valley begins veiled in quiet twilight indigo—not pitch black, never mud—and awakens brushstroke by brushstroke as the Dawnlings roll, hop, and carry light across the land.

---

## 2. Artistic Principles & Restraints
- **Silhouette First:** Every playable creature, platform lip, hazard, and collectible reads cleanly at a glance against both dusk and dawn palettes.
- **Plum-Ink Keylines (`#241638`):** Outlines use deep warm plum-indigo rather than harsh pure black, unifying foreground flora, characters, and geological strata.
- **Restrained Luminance:** Only meaningful gameplay anchors glow (Dawnling lantern buds, Sunseeds, Glimmers, Form Blooms, Aurora, and the Wake Frontier). No muddy bloom wash over the whole screen.
- **Zero Noisy Grain:** Paper tooth is a soft cold-press watercolor fiber (`<= 3%` contrast), never speckled static.
- **Negative Space & Parallax Depth:**
  - `0.05x–0.30x`: 4 watercolor hill/mountain wash layers with soft mist separation
  - `0.55x`: Mid-distant silhouette trees/archways
  - `1.00x`: Playable inked terrain, caverns, water pools, Dawnlings, entities, and botanical decor
  - `1.28x`: Dark foreground framing silhouettes (overhanging ferns, roots, kelp, pine boughs) around screen edges

---

## 3. Curated Color Script

| Role | Hush Hollow (Ch.1) | Slumber Reef (Ch.2) | Drowsy Drifts (Ch.3) |
|---|---|---|---|
| **Dusk Ramp (4-step)** | `#191436` / `#312B64` / `#5F579C` / `#C5BAE4` | `#0B1838` / `#1A3E6A` / `#4288A4` / `#BFE4E6` | `#121034` / `#282E68` / `#5D72B4` / `#D6E4FA` |
| **Sky (Night -> Rise -> Day)** | `#16143A` -> `#E699A2` -> `#68CED0` | `#0C173A` -> `#F2A49E` -> `#6DC8E4` | `#0E0D2E` -> `#F4A9BC` -> `#88CCF0` |
| **Terrain Lip / Surface** | `#A7D666` (Moss) | `#F2D294` (Sand) / `#86DDD4` | `#F2F6FC` (Snow) / `#B8EEFA` (Ice) |
| **Strata Bands** | `#63B586` -> `#2B827E` -> `#1D5668` | `#D9786C` -> `#4FB5AF` -> `#214D7C` | `#8ABCE6` -> `#4976B8` -> `#2A295E` |
| **Cavern Backdrop** | `#4E264F` / `#2D163A` | `#2E357C` / `#191F50` | `#2E2868` / `#1A1742` |
| **Interactive Focal Accent** | Sunseed `#FFCA4A`, Coral `#EB6E5B` | Pearl `#FFF1C8`, Coral `#FF7E78` | Aurora `#5AE0AE`, Ember `#FF8C48` |

---

## 4. Character Design Language (The Dawnlings)
- **Form:** Weighted soft-body mochi/teardrop with a grounded flat contact patch, dynamic velocity stretch, landing squash, and subtle tilt-pour downhill.
- **Keyline:** Smooth Catmull-Rom perimeter stroked with variable-width `#241638` plum ink.
- **Lantern Stalk:** Articulated 4-segment spring antenna emerging from the crown, tipped with a teardrop dewdrop lantern that glows warm amber (`#FFE488`) or shifts hue to indicate active Forms.
- **Face & Emotion:** Wide-set dark ink eyes with crisp cream catchlights (`#FFF8E8`), soft coral cheek ovals, natural blinking, gaze tracking toward nearby Sunseeds/threats, and reactive mouth expressions (peaceful `v` asleep, bright `o`/`u` when hopping, braced `><` on heavy landing).
- **States & Forms:**
  - *Asleep:* `#EAE4FA` -> `#9F8FD4` (moonlit pearl)
  - *Awake:* `#FFE7A0` -> `#FF926E` (warm sunrise)
  - *Wet:* `#FFA8C4` -> `#E2548E` (keeps lilac harmony in teal water)
  - *Puff:* `#FAF8FF` -> `#9ED4F0` (cloud-buoyant)
  - *Stone:* Rounded-square superellipse, `#CFCBE0` -> `#7E75A8`
  - *Ember:* `#FFE074` -> `#F0643C` (radiant hearth glow)

---

## 5. Environment, Props & Asset Inventory
All sprites are authored as clean, layered vector illustrations (SVG -> supersampled premultiplied RGBA PNG with bleed padding, zero rectangular clipping artifacts):
- **Botanicals:** `fern_tall`, `fern_curl`, `reed`, `moss_tuft`, `hanging_vine`, `cave_root`, `fg_fern`, `kelp`, `coral_fan`, `coral_branch`, `sea_anemone`, `pine_snow`, `pine_dark`, `frost_fern`
- **Storytelling Props:** `sign_stone` + engraved icons (`icon_tilt`, `icon_hop`, `icon_split`, `icon_gather`, `icon_dive`, `icon_ice`), `lantern_post`
- **Interactive Entities:** `sunseed`, `glimmer`, `bouncecap`, `jelly`, `prickle`, `tide_shell_closed`, `tide_shell_open`, `bloom_puff`, `bloom_stone`, `bloom_ember`, `plug_sleep`, `plug_awake`, `icicle`, `frozen_block`, `moonblossom`, `great_bud_closed`, `great_bud_open`
- **Ambient Life & FX:** `fish_a`, `fish_b`, `moth`, `ring_halo`, `soft_glow`, `spark_petal`
- **Expressions & UI:** Eye variants (`eye_open`, `eye_blink`, `eye_happy`, `eye_brace`), mouth variants, and HUD crests (`hud_seed`, `hud_glimmer`, `hud_secret`, `hud_pause`, `hud_sound_on`, `hud_sound_off`).
