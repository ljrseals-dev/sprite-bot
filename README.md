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
