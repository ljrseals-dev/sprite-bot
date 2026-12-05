// sprite-bot (C++20): command-line port of the Sprite Bot web app.
//   slice  – cut a sprite sheet into frame PNGs
//   pack   – pack frame PNGs into one sheet
//   atlas  – write TexturePacker-style JSON (Phaser / Godot / Unity importers)
//   glb    – inspect a .glb: skeleton, joints, animation clips, Mixamo bone names
//   prompt – build an image-generation prompt from the master prompt + a ship brief
//   rig    – rigging / mocap tool advisor
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#include <nlohmann/json.hpp>

#include "master_prompt.hpp"

namespace fs = std::filesystem;
using json = nlohmann::json;
using ojson = nlohmann::ordered_json;

namespace {

// ---------- tiny CLI helpers ----------
struct Args {
    std::vector<std::string> pos;
    std::map<std::string, std::string> opt;

    static Args parse(int argc, char** argv) {
        Args a;
        for (int i = 2; i < argc; ++i) {
            std::string s = argv[i];
            if (s.starts_with("--")) {
                if (i + 1 < argc && !std::string_view(argv[i + 1]).starts_with("--")) a.opt[s.substr(2)] = argv[++i];
                else a.opt[s.substr(2)] = "1";
            } else {
                a.pos.push_back(std::move(s));
            }
        }
        return a;
    }
    int num(const std::string& k, int def) const {
        auto it = opt.find(k);
        if (it == opt.end()) return def;
        int v = def;
        std::from_chars(it->second.data(), it->second.data() + it->second.size(), v);
        return v;
    }
    std::string str(const std::string& k, std::string def = {}) const {
        auto it = opt.find(k);
        return it == opt.end() ? def : it->second;
    }
};

int fail(std::string_view msg) {
    std::cerr << "error: " << msg << '\n';
    return 1;
}

// ---------- RGBA8 image ----------
struct Image {
    int w = 0, h = 0;
    std::vector<unsigned char> px;  // RGBA, row-major
};

std::optional<Image> load(const fs::path& p) {
    int w = 0, h = 0, n = 0;
    unsigned char* d = stbi_load(p.string().c_str(), &w, &h, &n, 4);
    if (!d) return std::nullopt;
    Image im{w, h, std::vector<unsigned char>(d, d + static_cast<size_t>(w) * h * 4)};
    stbi_image_free(d);
    return im;
}

bool save_png(const fs::path& p, const Image& im) {
    return stbi_write_png(p.string().c_str(), im.w, im.h, 4, im.px.data(), im.w * 4) != 0;
}

Image crop(const Image& s, int x, int y, int w, int h) {
    Image o{w, h, std::vector<unsigned char>(static_cast<size_t>(w) * h * 4)};
    for (int r = 0; r < h; ++r)
        std::copy_n(&s.px[(static_cast<size_t>(y + r) * s.w + x) * 4], static_cast<size_t>(w) * 4,
                    &o.px[static_cast<size_t>(r) * w * 4]);
    return o;
}

// ---------- slice ----------
int cmd_slice(const Args& a) {
    if (a.pos.empty()) return fail("usage: slice <sheet.png> --cols N --rows N [--out DIR]");
    auto im = load(a.pos[0]);
    if (!im) return fail("cannot read " + a.pos[0]);
    const int cols = a.num("cols", 1), rows = a.num("rows", 1);
    if (cols < 1 || rows < 1) return fail("--cols and --rows must be >= 1");
    const int fw = im->w / cols, fh = im->h / rows;
    if (fw < 1 || fh < 1) return fail("grid is larger than the image");
    if (im->w % cols || im->h % rows)
        std::cerr << std::format("warning: {}x{} is not divisible by {}x{}; edge pixels are dropped\n", im->w, im->h, cols, rows);
    const fs::path out = a.str("out", "frames");
    fs::create_directories(out);
    const auto base = fs::path(a.pos[0]).stem().string();
    for (int i = 0; i < cols * rows; ++i) {
        auto f = crop(*im, (i % cols) * fw, (i / cols) * fh, fw, fh);
        const auto name = out / std::format("{}_{:02}.png", base, i);
        if (!save_png(name, f)) return fail("cannot write " + name.string());
    }
    std::cout << std::format("wrote {} frames ({}x{}) to {}\n", cols * rows, fw, fh, out.string());
    return 0;
}

// ---------- pack ----------
int cmd_pack(const Args& a) {
    if (a.pos.size() < 2) return fail("usage: pack <f1.png> <f2.png> ... [--cols N] [--out sheet.png]");
    std::vector<Image> fr;
    for (const auto& p : a.pos) {
        auto im = load(p);
        if (!im) return fail("cannot read " + p);
        if (!fr.empty() && (im->w != fr[0].w || im->h != fr[0].h)) return fail(p + " differs in size from the first frame");
        fr.push_back(std::move(*im));
    }
    const int n = static_cast<int>(fr.size());
    const int cols = std::max(1, a.num("cols", std::min(n, 4)));
    const int rows = (n + cols - 1) / cols;
    const int fw = fr[0].w, fh = fr[0].h;
    Image sheet{cols * fw, rows * fh, std::vector<unsigned char>(static_cast<size_t>(cols) * fw * rows * fh * 4, 0)};
    for (int i = 0; i < n; ++i)
        for (int r = 0; r < fh; ++r)
            std::copy_n(&fr[i].px[static_cast<size_t>(r) * fw * 4], static_cast<size_t>(fw) * 4,
                        &sheet.px[(static_cast<size_t>((i / cols) * fh + r) * sheet.w + (i % cols) * fw) * 4]);
    const auto out = a.str("out", "sheet.png");
    if (!save_png(out, sheet)) return fail("cannot write " + out);
    std::cout << std::format("packed {} frames into {} ({}x{}, {}x{} grid)\n", n, out, sheet.w, sheet.h, cols, rows);
    return 0;
}

// ---------- atlas ----------
int cmd_atlas(const Args& a) {
    if (a.pos.empty()) return fail("usage: atlas <sheet.png> --cols N --rows N [--fps N] [--out file.json]");
    auto im = load(a.pos[0]);
    if (!im) return fail("cannot read " + a.pos[0]);
    const int cols = a.num("cols", 1), rows = a.num("rows", 1), fps = std::max(1, a.num("fps", 8));
    if (cols < 1 || rows < 1 || cols * rows < 2) return fail("slice grid needs at least 2 cells (--cols/--rows)");
    const int fw = im->w / cols, fh = im->h / rows;
    const fs::path src = a.pos[0];
    const auto base = src.stem().string();

    ojson frames = ojson::object(), names = ojson::array();
    for (int i = 0; i < cols * rows; ++i) {
        const auto name = std::format("{}_{:02}", base, i);
        ojson f;
        f["frame"] = {{"x", (i % cols) * fw}, {"y", (i / cols) * fh}, {"w", fw}, {"h", fh}};
        f["rotated"] = false;
        f["trimmed"] = false;
        f["spriteSourceSize"] = {{"x", 0}, {"y", 0}, {"w", fw}, {"h", fh}};
        f["sourceSize"] = {{"w", fw}, {"h", fh}};
        f["duration"] = 1000 / fps;
        frames[name] = f;
        names.push_back(name);
    }
    ojson meta;
    meta["image"] = src.filename().string();
    meta["size"] = {{"w", im->w}, {"h", im->h}};
    meta["scale"] = "1";
    meta["animations"][base] = names;
    ojson doc;
    doc["frames"] = frames;
    doc["meta"] = meta;

    const auto out = a.str("out", (src.parent_path() / (base + ".json")).string());
    std::ofstream(out) << doc.dump(2) << '\n';
    std::cout << std::format("wrote {} ({} frames @ {} fps)\n", out, cols * rows, fps);
    return 0;
}

// ---------- GLB inspector ----------
int cmd_glb(const Args& a) {
    if (a.pos.empty()) return fail("usage: glb <model.glb>");
    std::ifstream f(a.pos[0], std::ios::binary);
    if (!f) return fail("cannot open " + a.pos[0]);
    const std::vector<char> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto u32 = [&](size_t o) {
        std::uint32_t v = 0;
        std::memcpy(&v, &b[o], 4);  // GLB is little-endian; fine on x86/ARM
        return v;
    };
    if (b.size() < 20 || u32(0) != 0x46546C67u || u32(16) != 0x4E4F534Au) return fail("not a valid .glb (no JSON chunk)");
    const size_t len = u32(12);
    if (20 + len > b.size()) return fail("truncated .glb");
    json j;
    try {
        j = json::parse(b.begin() + 20, b.begin() + 20 + static_cast<std::ptrdiff_t>(len));
    } catch (const std::exception& e) {
        return fail(std::string("bad JSON chunk: ") + e.what());
    }

    std::set<int> joints;
    for (const auto& s : j.value("skins", json::array()))
        for (const auto& id : s.value("joints", json::array())) joints.insert(id.get<int>());
    bool mixamo = false;
    for (const auto& n : j.value("nodes", json::array()))
        if (n.value("name", "").starts_with("mixamorig")) mixamo = true;

    const auto skins = j.value("skins", json::array()).size();
    std::cout << std::format("file:    {}\nmeshes:  {}\nnodes:   {}\n", a.pos[0], j.value("meshes", json::array()).size(),
                             j.value("nodes", json::array()).size());
    if (skins) std::cout << std::format("skeleton: yes, {} joints{}\n", joints.size(), mixamo ? " (Mixamo bone names OK)" : " (non-Mixamo names; retargeting may need a bone map)");
    else std::cout << "skeleton: NONE (static mesh). Run `sprite-bot rig humanoid` for auto-rig options.\n";
    const auto anims = j.value("animations", json::array());
    std::cout << std::format("clips:   {}\n", anims.size());
    int i = 0;
    for (const auto& an : anims) std::cout << std::format("  [{}] {} ({} channels)\n", i++, an.value("name", "unnamed"), an.value("channels", json::array()).size());
    return 0;
}

// ---------- prompt builder ----------
std::vector<std::string> split(const std::string& s, char d) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    for (std::string t; std::getline(ss, t, d);)
        if (!t.empty()) out.push_back(t);
    return out;
}

int cmd_prompt(const Args& a) {
    const auto ship = a.str("ship");
    if (ship.empty())
        return fail("usage: prompt --ship \"description\" [--palette \"colors\"] [--sheet ortho|roll|both] [--angles 0,45,90,...] [--out file.txt]");
    const auto sheet = a.str("sheet", "both");
    if (sheet != "ortho" && sheet != "roll" && sheet != "both") return fail("--sheet must be ortho, roll or both");

    std::string p(kMasterPrompt);
    p += "\n\nSHIP BRIEF (apply exactly; do not invent a different design):\n";
    p += std::format("- Design: {}\n", ship);
    p += std::format("- Palette and markings: {}\n", a.str("palette", "as described in the design"));
    p += "- Nose direction, scale and camera are identical in every view and pose.\n";
    if (sheet == "ortho") p += "- Deliver ONLY the Orthographic Multi-View Sheet.\n";
    else if (sheet == "roll") p += "- Deliver ONLY the Roll & Spin Sprite Sheet.\n";
    else p += "- Deliver the Orthographic Multi-View Sheet first, then the Roll & Spin Sprite Sheet.\n";
    if (sheet != "ortho") {
        std::string angles;
        for (const auto& s : split(a.str("angles", "0,45,90,135,180,225,270,315"), ',')) angles += (angles.empty() ? "" : ", ") + s + "°";
        p += std::format("- Roll angles: {}\n", angles);
    }
    if (const auto out = a.str("out"); !out.empty()) {
        std::ofstream(out) << p << '\n';
        std::cout << "wrote " << out << '\n';
    } else {
        std::cout << p << '\n';
    }
    return 0;
}

// ---------- rig advisor ----------
struct Tool {
    std::string_view name, blurb, repo;
};
const std::map<std::string_view, Tool> kTools{
    {"unirig", {"UniRig", "Auto-rigs any shape (deer, dragons, birds, anime) and predicts skin weights; exports Blender/VRM. Code is MIT; check the HuggingFace weights terms before commercial use.", "VAST-AI-Research/UniRig"}},
    {"mesh2motion", {"Mesh2Motion", "Free in-browser Mixamo: drop a GLB/FBX, auto-skin, apply CC0 animations (humanoid, quadruped, bird, dragon).", "Mesh2Motion/mesh2motion-app"}},
    {"mia", {"Make-It-Animatable", "Humanoid mesh (even 3DGS) to Mixamo skeleton in under a second, with finger weights. MIT; needs Blender/bpy.", "jasongzy/Make-It-Animatable"}},
    {"mocap", {"mixamo-llm-mocap", "Video to Mixamo animation with foot-locking. Code is MIT, but GVHMR/SMPL-X weights are non-commercial. Needs Blender 5.1+ and ~8GB CUDA VRAM.", "squall01337/mixamo-llm-mocap"}},
    {"freemocap", {"FreeMoCap", "2-3 cameras to markerless body/hand/face capture. AGPL-3.0: exported animation is fine in a game; a modified public service must be open-sourced.", "freemocap/freemocap"}},
    {"inochi", {"Inochi2D / Inochi Creator", "Open-source 2D puppet rigging from layered PSDs with hair/skirt physics. BSD-2.", "Inochi2D/inochi-creator"}},
};

int cmd_rig(const Args& a) {
    const std::string q = a.pos.empty() ? "" : a.pos[0];
    std::vector<std::string_view> pick;
    if (q == "humanoid" || q == "human") pick = {"mesh2motion", "mia"};
    else if (q == "dragon" || q == "creature" || q == "animal") pick = {"unirig", "mesh2motion"};
    else if (q == "video") pick = {"mocap", "freemocap"};
    else if (q == "cameras") pick = {"freemocap"};
    else if (q == "2d" || q == "psd") pick = {"inochi"};
    else return fail("usage: rig humanoid|dragon|video|cameras|2d");
    for (auto k : pick) {
        const auto& t = kTools.at(k);
        std::cout << std::format("{}\n  {}\n  https://github.com/{}\n\n", t.name, t.blurb, t.repo);
    }
    std::cout << "Export the result as .glb, then run: sprite-bot glb <file.glb>\n";
    return 0;
}

int usage() {
    std::cout << "sprite-bot: sprite sheet, GLB and prompt toolkit (C++20)\n\n"
                 "  slice  <sheet.png> --cols N --rows N [--out DIR]\n"
                 "  pack   <f1.png> <f2.png> ... [--cols N] [--out sheet.png]\n"
                 "  atlas  <sheet.png> --cols N --rows N [--fps N] [--out file.json]\n"
                 "  glb    <model.glb>\n"
                 "  prompt --ship \"...\" [--palette \"...\"] [--sheet ortho|roll|both] [--angles 0,45,...] [--out file]\n"
                 "  rig    humanoid|dragon|video|cameras|2d\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string cmd = argv[1];
    const Args args = Args::parse(argc, argv);
    const std::map<std::string, std::function<int(const Args&)>> table{
        {"slice", cmd_slice}, {"pack", cmd_pack}, {"atlas", cmd_atlas}, {"glb", cmd_glb}, {"prompt", cmd_prompt}, {"rig", cmd_rig}};
    if (auto it = table.find(cmd); it != table.end()) return it->second(args);
    if (cmd == "help" || cmd == "--help") return usage();
    return fail("unknown command '" + cmd + "' (try: sprite-bot help)");
}
