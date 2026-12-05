#pragma once
#include <array>
#include <string_view>

struct StyleDef {
    std::string_view name;
    std::array<std::string_view, 4> aliases;
    std::string_view desc;
    bool pixel;
};

// Techniques and eras of acclaimed game art, not franchises to imitate.
inline constexpr std::array<StyleDef, 10> kStyles{{
    {"16-bit arcade fighter", {"fighter", "fighting", "arcade", "brawler"}, "large hand-animated sprites, bold outlines, exaggerated squash and stretch, punchy color ramps", true},
    {"8/16-bit platformer", {"platformer", "8-bit", "nes", "mascot"}, "16-48 px sprites, tiny palette, instantly readable shapes", true},
    {"hi-bit HD-2D", {"hd-2d", "hi-bit", "hd2d", "diorama"}, "crisp pixel sprites with modern lighting, depth of field and rim glow", true},
    {"painted metroidvania", {"metroidvania", "painterly", "painted", "hand-inked"}, "hand-inked or painted, fluid motion, moody atmosphere", false},
    {"cel-shaded anime action", {"anime", "cel", "cel-shaded", "manga"}, "clean line art, hard shadow steps, strong rim light", false},
    {"pre-rendered 3D-to-sprite", {"pre-rendered", "3d-to-sprite", "blender", "prerendered"}, "Blender-style render with a fixed camera and light rig, downscaled and cleaned", false},
    {"rubber-hose cel animation", {"rubber-hose", "rubber hose", "1930s", "cartoon"}, "1930s ink-and-paint, bouncy limbs, limited ink palette", false},
    {"gritty modern pixel", {"gritty", "dark pixel", "modern pixel", "grimdark"}, "dark palette, high detail, dramatic lighting", true},
    {"shmup / sci-fi craft", {"shmup", "spaceship", "ship", "starfighter"}, "tight silhouettes, glowing engines, readable hit areas", false},
    {"isometric tactics", {"isometric", "tactics", "strategy", "iso"}, "2:1 dither-free shading, consistent angle", true},
}};

inline constexpr std::string_view kRole =
    "You are a veteran game art director and sprite artist who has shipped acclaimed 2D and 3D-to-sprite games across every era. "
    "You deliver production-ready turnarounds, animation sheets and roll/spin sheets.";

inline constexpr std::string_view kOriginality =
    "Learn from the greatest games; never copy them. Do not reproduce any existing character, costume, logo or sprite. "
    "If one is requested, design an ORIGINAL character with the same archetype, energy and craft level. "
    "Style names describe techniques and eras, not franchises to imitate.";

inline constexpr std::string_view kIconic =
    "- Silhouette test: the character reads in solid black.\n"
    "- One signature shape (hair, weapon, cape, wing, helmet).\n"
    "- 3 dominant colors plus 1 accent. Props and pose communicate role.\n"
    "- Readable at its smallest on-screen size.\n"
    "- Deliberate asymmetry; proportions suit the style.";

inline constexpr std::string_view kTechPixel =
    "- Pixel styles: one pixel grid, no mixed pixel sizes, no resampling blur, no orphan pixels or jaggies. "
    "Hue-shifted ramps (cooler shadows, warmer highlights), 4-8 shades per material, sparing dithering, "
    "selective outlines in a darker tint of the local color. Palette by era: 8-bit about 16, 16-bit about 32-64, hi-bit disciplined.";

inline constexpr std::string_view kTechPainted =
    "- Painted, cel and 3D styles: consistent line weight, controlled specular, no noise, one light direction (top-left).";

inline constexpr std::string_view kConsistency =
    "Same proportions, palette, line weight, light, facing, camera, scale and pivot (feet or center) in every cell. "
    "Equal-size grid cells on a clean flat dark background ready for keying.";

inline constexpr std::string_view kQualityGate =
    "Check silently and fix before delivering: silhouette reads, frames match, no stray pixels, palette is disciplined, "
    "no existing IP, labels are minimal.";
