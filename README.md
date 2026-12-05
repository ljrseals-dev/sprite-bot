# sprite-bot (C++20)

Command-line port of the Sprite Bot web app, plus your high-end sci-fi sprite-sheet master prompt (`src/master_prompt.hpp`).

    sprite-bot slice sheet.png --cols 4 --rows 2 --out frames
    sprite-bot pack frames/*.png --cols 4 --out sheet.png
    sprite-bot atlas sheet.png --cols 4 --rows 2 --fps 12      # JSON for Phaser/Godot/Unity importers
    sprite-bot glb ship.glb                                     # skeleton, joints, clips, Mixamo bone names
    sprite-bot prompt --ship "delta-wing interceptor, triple engines" --palette "matte black, violet trim, orange canopy" --sheet both
    sprite-bot rig humanoid|dragon|video|cameras|2d

## Build
Needs GCC 13+ (or Clang 17+/libc++ with <format>) and CMake 3.24+. Dependencies (nlohmann/json, stb) are fetched by CMake.

    cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j

## Not included
The 3D viewer, turntable and clip baking from the web version need a renderer; use the web app or Blender for those.
Add a LICENSE before publishing.

## The whole process (static character to animated sprites)
    sprite-bot doctor                         # 1. check Python / Blender / GPU VRAM against each tool's stated needs
    sprite-bot plan humanoid --engine godot --emit pipeline.sh
                                              # 2-3. pick rig + animation tools; emits a script that clones them
    ./pipeline.sh rigged.glb sheet.png 4 2 12 # 4-6. after you export a .glb: verify, then slice + atlas
    sprite-bot verify rigged.glb              # skeleton, Mixamo bone mapping (22 bones), clip duration/keys
    sprite-bot bake sheet.png --cols 4 --rows 2 --fps 12
Asset types for `plan`: humanoid, dragon, image, video, cameras, 2d. The generated script does not run the third-party tools for you (their install and CLI steps are in their READMEs); it clones them, waits for your exported .glb, and runs the checks.
Foot-slide checking is not implemented.
Tools covered: UniRig, AssetFurnace, Make-It-Animatable, Mesh2Motion, mixamo-llm-mocap, FreeMoCap, Inochi2D. Check each tool's license (non-commercial weights in mixamo-llm-mocap's dependencies, AGPL for FreeMoCap).

## Style-blended prompts and the offline model
    sprite-bot styles                                   # 10 styles; blend with weights
    sprite-bot prompt "storm brawler, anime and arcade fighter, purple and gold, 64px, animation"
    sprite-bot prompt --character "original sky-pirate gunner" --style "hi-bit HD-2D:0.7, painted metroidvania:0.3" --sheet animation --actions idle,run,attack
    sprite-bot prompt "interceptor with triple engines, roll spin sheet" --llm     # optional local model writes the character concept
    sprite-bot weights [model.gguf]                      # verify GGUF header, or print how to get one
Without a model, a built-in heuristic reads the brief (styles, sheet type, size, colors, actions) and prints its assumptions on stderr. With `--llm`, the character concept comes from a local GGUF model run through llama.cpp's `llama-cli`; weights are never bundled. `scripts/build_llama.sh` and `scripts/fetch_weights.sh` set it up; the default model names in the script need confirming on Hugging Face, and llama.cpp flags vary by version (override with `SPRITE_BOT_LLM_CMD`).
The prompt asks for ORIGINAL characters in the chosen styles and tells the image model not to reproduce existing characters.

## Concept art to animated character (Claude Code + Tripo + Blender)
    sprite-bot plan concept --engine godot --emit pipeline.sh
Stages: concept art -> Tripo SDK (3D model, needs a Tripo account) -> Blender MCP (cleanup, armature) -> animation retargeting add-on (Mixamo clips) -> .glb -> `verify` -> `bake`. `plan concept` prints a ready-to-paste Claude Code prompt. The three repo paths come from a social post and were not verified; the generated script reports a failed clone instead of stopping.

## Character library
    sprite-bot library list
    sprite-bot library prompt storm-brawler --for-3d      # prompt tuned for image-to-3D (A-pose, flat light, separate views)
    sprite-bot library add my-hero "armored duelist, gold and crimson, 64px" --style "16-bit arcade fighter:0.7,cel-shaded anime action:0.3" --image art/hero_front.png,art/hero_side.png
`library/characters.json` holds 8 original seed characters; add your own and attach image paths. `prompt --for-3d` produces reference sheets suited to Tripo's multiview_to_model (front/left/back/right).

## Verified against the repos' READMEs
Tripo SDK (official, MIT; `pip install "tripo3d>=1.0.0,<2.0.0"`, key in `TRIPO_API_KEY`, v2 API shut down), MCP for Blender (`ahujasid/mcp-for-blender`, renamed from blender-mcp; GPL-3.0 from 2.4.0; `uvx mcp-for-blender setup`), Blender Animation Retargeting (zip add-on; has Correct Feet Position IK for foot sliding and baking options).

    sprite-bot library gallery            # writes library/index.html: cards with images (relative paths), styles, palette, prompt command
