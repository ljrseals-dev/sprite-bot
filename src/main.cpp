// sprite-bot (C++20): command-line port of the Sprite Bot web app.
//   slice  – cut a sprite sheet into frame PNGs
//   pack   – pack frame PNGs into one sheet
//   atlas  – write TexturePacker-style JSON (Phaser / Godot / Unity importers)
//   glb    – inspect a .glb: skeleton, joints, animation clips, Mixamo bone names
//   prompt – build an image-generation prompt from the master prompt + a ship brief
//   rig    – rigging / mocap tool advisor
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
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
    {"assetfurnace", {"AssetFurnace / image-to-3dlab", "Local workstation: one image or sentence to a textured 3D model to auto-rigged animation; Unity Humanoid bone names. Apple Silicon, NVIDIA and AMD. Apache-2.0.", "Bingeljell/image-to-3dlab"}},
    {"tripo", {"Tripo Python SDK", "Official SDK (MIT): text, image and multi-view to 3D, rigging, one-shot auto rig + retarget. Install: pip install \"tripo3d>=1.0.0,<2.0.0\"; key in TRIPO_API_KEY. Needs a Tripo account; generations use credits. The v2 API is shut down, so use 1.x.", "Tripo-Developer/tripo-python-sdk"}},
    {"blendermcp", {"MCP for Blender", "Formerly blender-mcp. Lets Claude drive Blender: run Python, multi-angle look(), Tripo/Meshy generation, Poly Haven assets. GPL-3.0 since 2.4.0. Setup: uvx mcp-for-blender setup. The addon socket is unauthenticated (keep it on localhost); telemetry content is opt-in.", "ahujasid/mcp-for-blender"}},
    {"retarget", {"Blender Animation Retargeting", "Add-on that transfers animation between armatures: map bones, align the rest pose, optional IK Correct Feet Position for foot sliding, then bake. Install from the repo zip.", "Mwni/blender-animation-retargeting"}},
    {"inochi", {"Inochi2D / Inochi Creator", "Open-source 2D puppet rigging from layered PSDs with hair/skirt physics. BSD-2.", "Inochi2D/inochi-creator"}},
};

int cmd_rig(const Args& a) {
    const std::string q = a.pos.empty() ? "" : a.pos[0];
    std::vector<std::string_view> pick;
    if (q == "humanoid" || q == "human") pick = {"mesh2motion", "mia"};
    else if (q == "dragon" || q == "creature" || q == "animal") pick = {"unirig", "mesh2motion"};
    else if (q == "video") pick = {"mocap", "freemocap"};
    else if (q == "cameras") pick = {"freemocap"};
    else if (q == "image") pick = {"assetfurnace", "mesh2motion"};
    else if (q == "concept") pick = {"tripo", "blendermcp", "retarget"};
    else if (q == "2d" || q == "psd") pick = {"inochi"};
    else return fail("usage: rig humanoid|dragon|image|concept|video|cameras|2d");
    for (auto k : pick) {
        const auto& t = kTools.at(k);
        std::cout << std::format("{}\n  {}\n  https://github.com/{}\n\n", t.name, t.blurb, t.repo);
    }
    std::cout << "Export the result as .glb, then run: sprite-bot glb <file.glb>\n";
    return 0;
}

// ---------- environment probe (POSIX popen; Windows uses _popen) ----------
#ifdef _WIN32
#define SB_POPEN _popen
#define SB_PCLOSE _pclose
#define SB_NULL " 2>nul"
#else
#define SB_POPEN popen
#define SB_PCLOSE pclose
#define SB_NULL " 2>/dev/null"
#endif

std::string run_first_line(const std::string& cmd) {
    std::string out;
    if (FILE* p = SB_POPEN((cmd + SB_NULL).c_str(), "r")) {
        char buf[512];
        if (std::fgets(buf, sizeof buf, p)) out = buf;
        SB_PCLOSE(p);
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

struct Env {
    std::string python, blender, gpu;
    int blender_major = 0, blender_minor = 0, vram_mb = 0;
    bool git = false, cmake = false;
};

Env probe() {
    Env e;
    e.python = run_first_line("python3 --version");
    if (e.python.empty()) e.python = run_first_line("python --version");
    e.blender = run_first_line("blender --version");
    (void)std::sscanf(e.blender.c_str(), "Blender %d.%d", &e.blender_major, &e.blender_minor);
    const auto g = run_first_line("nvidia-smi --query-gpu=name,memory.total --format=csv,noheader,nounits");
    if (const auto c = g.rfind(','); c != std::string::npos) {
        e.gpu = g.substr(0, c);
        e.vram_mb = std::atoi(g.c_str() + c + 1);
    }
    e.git = !run_first_line("git --version").empty();
    e.cmake = !run_first_line("cmake --version").empty();
    return e;
}

// Requirements below are the ones stated in the tools' write-ups; always confirm in each README.
std::pair<bool, std::string> readiness(std::string_view k, const Env& e) {
    const bool py = !e.python.empty(), bl = e.blender_major > 0;
    if (k == "mesh2motion") return {true, "runs in your browser, no install"};
    if (k == "inochi") return {true, "standalone desktop app"};
    if (k == "mia") return {bl, bl ? "Blender found" : "needs Blender (bpy scripts); not found"};
    if (k == "mocap") {
        const bool ok = (e.blender_major > 5 || (e.blender_major == 5 && e.blender_minor >= 1)) && e.vram_mb >= 8000;
        return {ok, std::format("needs Blender 5.1+ and ~8GB CUDA VRAM; found Blender {}.{}, {} MB VRAM", e.blender_major, e.blender_minor, e.vram_mb)};
    }
    if (k == "freemocap") return {py, !py ? std::string("Python not found") : e.vram_mb ? std::string("NVIDIA GPU found") : std::string("no NVIDIA GPU found; CPU mode works but is slower")};
    if (k == "tripo") return {py, "needs Python and a Tripo account/API key"};
    if (k == "blendermcp" || k == "retarget") return {bl, bl ? "Blender found" : "needs Blender; not found"};
    if (k == "unirig" || k == "assetfurnace") return {py, "check the README for exact Python/GPU requirements"};
    return {false, "unknown tool"};
}

int cmd_doctor(const Args&) {
    const Env e = probe();
    auto line = [](std::string_view what, const std::string& v) { std::cout << std::format("  {:<8} {}\n", what, v.empty() ? "not found" : v); };
    std::cout << "Environment\n";
    line("python", e.python);
    line("blender", e.blender);
    line("gpu", e.gpu.empty() ? "" : std::format("{} ({} MB)", e.gpu, e.vram_mb));
    line("git", e.git ? "yes" : "");
    line("cmake", e.cmake ? "yes" : "");
    std::cout << "\nTool readiness\n";
    for (const auto& [k, t] : kTools) {
        const auto [ok, why] = readiness(k, e);
        std::cout << std::format("  [{}] {:<28} {}\n", ok ? "ok" : "!!", t.name, why);
    }
    return 0;
}

// ---------- verify: skeleton, Mixamo bone mapping, clips ----------
int cmd_verify(const Args& a) {
    if (a.pos.empty()) return fail("usage: verify <model.glb>");
    std::ifstream f(a.pos[0], std::ios::binary);
    if (!f) return fail("cannot open " + a.pos[0]);
    const std::vector<char> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (b.size() < 20) return fail("not a valid .glb");
    std::uint32_t magic = 0, jlen = 0, jtype = 0;
    std::memcpy(&magic, &b[0], 4);
    std::memcpy(&jlen, &b[12], 4);
    std::memcpy(&jtype, &b[16], 4);
    if (magic != 0x46546C67u || jtype != 0x4E4F534Au || 20 + static_cast<size_t>(jlen) > b.size()) return fail("not a valid .glb");
    json j;
    try {
        j = json::parse(b.begin() + 20, b.begin() + 20 + static_cast<std::ptrdiff_t>(jlen));
    } catch (const std::exception& e) {
        return fail(std::string("bad JSON chunk: ") + e.what());
    }

    static constexpr std::array<std::string_view, 22> kRequired{
        "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head", "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "RightShoulder",
        "RightArm", "RightForeArm", "RightHand", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "RightUpLeg", "RightLeg",
        "RightFoot", "RightToeBase"};
    std::set<std::string> have;
    bool prefixed = false;
    for (const auto& n : j.value("nodes", json::array())) {
        std::string name = n.value("name", "");
        if (name.starts_with("mixamorig")) {
            prefixed = true;
            name.erase(0, 9);
            if (!name.empty() && (name[0] == ':' || name[0] == '_')) name.erase(0, 1);
        }
        have.insert(name);
    }
    const bool skinned = !j.value("skins", json::array()).empty();
    std::vector<std::string_view> missing;
    for (auto r : kRequired)
        if (!have.contains(std::string(r))) missing.push_back(r);

    std::cout << std::format("skeleton: {}\n", skinned ? "yes" : "NONE (static mesh)");
    std::cout << std::format("bone names: {} ({} of {} Mixamo humanoid bones found)\n",
                             prefixed ? "Mixamo-prefixed" : "no Mixamo prefix", kRequired.size() - missing.size(), kRequired.size());
    if (!missing.empty() && skinned) {
        std::cout << "  missing:";
        for (auto m : missing) std::cout << ' ' << m;
        std::cout << "\n  (fine for non-humanoids; for humanoids retarget or add a bone map)\n";
    }

    const auto acc = j.value("accessors", json::array());
    const auto anims = j.value("animations", json::array());
    bool clips_ok = !anims.empty();
    std::cout << std::format("clips: {}\n", anims.size());
    int idx = 0;
    for (const auto& an : anims) {
        double dur = 0;
        size_t keys = 0;
        for (const auto& s : an.value("samplers", json::array())) {
            const int i = s.value("input", -1);
            if (i < 0 || i >= static_cast<int>(acc.size())) continue;
            keys = std::max<size_t>(keys, acc[i].value("count", 0));
            if (acc[i].contains("max") && acc[i]["max"].is_array() && !acc[i]["max"].empty()) dur = std::max(dur, acc[i]["max"][0].get<double>());
        }
        std::map<std::string, int> paths;
        for (const auto& c : an.value("channels", json::array()))
            if (c.contains("target")) ++paths[c["target"].value("path", "?")];
        std::string ps;
        for (const auto& [p, n] : paths) ps += std::format(" {}={}", p, n);
        const double fps = dur > 0 && keys > 1 ? (keys - 1) / dur : 0;
        std::cout << std::format("  [{}] {}: {:.2f}s, {} keys (~{:.0f} fps),{}\n", idx++, an.value("name", "unnamed"), dur, keys, fps, ps);
        if (dur <= 0) clips_ok = false;
    }
    std::cout << "foot-slide check: not implemented (needs forward kinematics across the clip); inspect in Blender or the viewer.\n";
    const bool pass = skinned && clips_ok;
    std::cout << (pass ? "RESULT: skeleton and clips look usable.\n" : "RESULT: attention needed (no skeleton, no clips, or zero-length clip).\n");
    return skinned ? 0 : 2;
}

// ---------- bake: slice + atlas in one step ----------
int cmd_bake(const Args& a) {
    if (int r = cmd_slice(a)) return r;
    Args at = a;
    at.opt.erase("out");  // --out names the frames dir for slice, the JSON path for atlas
    return cmd_atlas(at);
}

// ---------- plan: the whole process for one asset type ----------
int cmd_plan(const Args& a) {
    static const std::map<std::string, std::vector<std::string_view>> kPaths{
        {"humanoid", {"mesh2motion", "mia"}}, {"dragon", {"unirig", "mesh2motion"}}, {"image", {"assetfurnace", "mesh2motion"}}, {"concept", {"tripo", "blendermcp", "retarget"}},
        {"video", {"mocap", "freemocap"}},    {"cameras", {"freemocap"}},            {"2d", {"inochi"}}};
    if (a.pos.empty() || !kPaths.contains(a.pos[0])) {
        std::cout << "THE PROCESS: static character -> animated sprites\n"
                     "  1. doctor   check Python / Blender / GPU VRAM\n"
                     "  2. rig      UniRig (any shape) | Mesh2Motion (browser) | Make-It-Animatable (humanoid)\n"
                     "  3. animate  CC0 library (Mesh2Motion) | video mocap (mixamo-llm-mocap) | cameras (FreeMoCap)\n"
                     "  4. export   .glb with skeleton + clips\n"
                     "  5. verify   sprite-bot verify model.glb (bones, clips, durations)\n"
                     "  6. bake     render frames (Blender or the web viewer), then sprite-bot bake sheet.png --cols N --rows N\n"
                     "  7. import   Godot 4 / Unity\n"
                     "  2D art: Inochi2D replaces steps 2-5.\n\n"
                     "usage: plan humanoid|dragon|image|concept|video|cameras|2d [--engine godot|unity] [--emit pipeline.sh]\n";
        return a.pos.empty() ? 0 : 1;
    }
    const auto& asset = a.pos[0];
    const auto engine = a.str("engine", "godot");
    if (engine != "godot" && engine != "unity") return fail("--engine must be godot or unity");
    const Env env = probe();
    const std::string engine_note = engine == "godot" ? "Godot 4: drop the .glb into the project, open it as a new inherited scene, and play the clips from its AnimationPlayer."
                                                      : "Unity: import the file, set Rig > Animation Type to Humanoid, then open Configure Avatar and confirm the bone mapping.";

    std::cout << std::format("PLAN for '{}' targeting {}\n\n", asset, engine);
    int step = 1;
    for (auto k : kPaths.at(asset)) {
        const auto& t = kTools.at(k);
        const auto [ok, why] = readiness(k, env);
        std::cout << std::format("{}. [{}] {}: {}\n   {}\n   https://github.com/{}\n", step++, ok ? "ok" : "!!", t.name, why, t.blurb, t.repo);
    }
    std::cout << std::format("{}. Export a .glb (skeleton + clips), then: sprite-bot verify model.glb\n", step++);
    std::cout << std::format("{}. Render frames, then: sprite-bot bake sheet.png --cols N --rows N --fps 12\n", step++);
    std::cout << std::format("{}. {}\n", step, engine_note);
    if (asset == "concept")
        std::cout << R"PR(
Paste into Claude Code:
  I have character concept art at <path> (plus front/left/back/right views if I made them: see `sprite-bot prompt --for-3d`). Use the Tripo Python SDK
  (tripo3d 1.x; the API key is in the TRIPO_API_KEY environment variable and must never be printed): multiview_to_model if I gave several views, otherwise
  image_to_model. Ask me before spending credits. Download the result as GLB. In Blender through MCP, fix scale, orientation and origin and show me
  look(angles) to check it. If there is no armature, use Tripo rigging or add a humanoid one. Import the Mixamo FBX I downloaded as the source armature,
  then use the Mwni retargeting add-on: map the bones, set up the rest-pose alignment, turn on Correct Feet Position to reduce foot sliding, and bake
  with Bake Mapped Bones Only. Export a .glb with the animation and run `sprite-bot verify` on it.
Setup: pip install "tripo3d>=1.0.0,<2.0.0" ; claude mcp add blender uvx mcp-for-blender ; uvx mcp-for-blender install-addon ; install the retargeting add-on from its repo zip.
Mixamo needs a free Adobe account (check its terms). Expect to hand-fix weights and deformation on complex characters.
)PR";

    if (const auto out = a.str("emit"); !out.empty()) {
        std::string sh = std::format("#!/usr/bin/env bash\n# Generated by: sprite-bot plan {} --engine {}\nset -euo pipefail\nmkdir -p third_party\n", asset, engine);
        for (auto k : kPaths.at(asset)) {
            const auto& t = kTools.at(k);
            if (k == "mesh2motion") {
                sh += "echo 'Open https://mesh2motion.org in your browser (no install).'\n";
                continue;
            }
            const auto dir = std::string(t.repo.substr(t.repo.find('/') + 1));
            sh += std::format("[ -d third_party/{0} ] || git clone --depth 1 https://github.com/{1}.git third_party/{0} || echo 'could not clone {1}; check the repo URL'\n", dir, t.repo);
            sh += std::format("echo 'Install and run {}: https://github.com/{}#readme, then export a .glb.'\n", t.name, t.repo);
        }
        sh += R"SH(GLB="${1:?usage: pipeline.sh rigged.glb [sheet.png cols rows [fps]]}"
sprite-bot verify "$GLB"
if [ "$#" -ge 4 ]; then sprite-bot bake "$2" --cols "$3" --rows "$4" --fps "${5:-12}"; fi
)SH";
        sh += std::format("echo '{}'\n", engine_note);
        std::ofstream(out) << sh;
        fs::permissions(out, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add);
        std::cout << "\nwrote " << out << "\n";
    }
    return 0;
}

// ---------- prompt builder: style weights, offline heuristics, optional local LLM ----------
std::string lc(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(std::string s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}
std::string norm(std::string s) {  // lowercase, punctuation to spaces (keeps '-'), padded for whole-word search
    for (auto& c : s) c = (std::isalnum(static_cast<unsigned char>(c)) || c == '-') ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : ' ';
    return " " + s + " ";
}
void replace_all(std::string& s, const std::string& from, const std::string& to) {
    for (size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += to.size()) s.replace(p, from.size(), to);
}
std::string run_all(const std::string& cmd) {
    std::string out;
    if (FILE* p = SB_POPEN((cmd + SB_NULL).c_str(), "r")) {
        char buf[512];
        while (std::fgets(buf, sizeof buf, p)) out += buf;
        SB_PCLOSE(p);
    }
    return out;
}

struct Pick {
    size_t idx;
    double w;
};
struct Act {
    std::string_view name, frames;
};
constexpr std::array<Act, 7> kActs{{{"idle", "4-8"}, {"walk", "6-8"}, {"run", "8"}, {"jump", "4-6"}, {"attack", "5-8 (windup, strike, recovery)"}, {"hit", "2-3"}, {"death", "6-10"}}};

struct Brief {
    std::vector<Pick> styles;
    std::string character, palette = "art director's choice", sheet = "all";
    int size = 64;
    std::vector<std::string> actions;
    bool style_defaulted = false;
};

std::optional<size_t> find_style(const std::string& q) {
    const auto t = lc(trim(q));
    if (t.empty()) return std::nullopt;
    if (std::isdigit(static_cast<unsigned char>(t[0]))) {
        const int n = std::atoi(t.c_str());
        if (n >= 1 && n <= static_cast<int>(kStyles.size())) return static_cast<size_t>(n - 1);
    }
    for (size_t i = 0; i < kStyles.size(); ++i) {
        const auto name = lc(std::string(kStyles[i].name));
        if (name.find(t) != std::string::npos) return i;
        for (auto al : kStyles[i].aliases)
            if (!al.empty() && lc(std::string(al)) == t) return i;
    }
    return std::nullopt;
}

// "16-bit arcade fighter:0.7, cel-shaded anime action:0.3"  or  "2+5"  (unweighted = equal share)
std::vector<Pick> parse_styles(std::string spec, std::string& err) {
    std::ranges::replace(spec, '+', ',');
    std::vector<Pick> out;
    for (const auto& part : split(spec, ',')) {
        std::string name = part;
        double w = 1.0;
        if (const auto c = part.rfind(':'); c != std::string::npos) {
            name = part.substr(0, c);
            w = std::atof(part.c_str() + c + 1);
        }
        const auto idx = find_style(name);
        if (!idx) {
            err = "unknown style '" + trim(name) + "' (see: sprite-bot styles)";
            return {};
        }
        if (w <= 0) w = 1.0;
        out.push_back({*idx, w});
    }
    std::ranges::sort(out, [](const Pick& a, const Pick& b) { return a.w > b.w; });
    if (out.size() > 3) out.resize(3);
    double sum = 0;
    for (const auto& p : out) sum += p.w;
    for (auto& p : out) p.w /= sum;
    return out;
}

// Offline heuristics: no model needed.
Brief heuristics(const std::string& text) {
    Brief b;
    const auto t = norm(text);
    auto has = [&](std::string_view w) {
        const auto s = std::string(w);
        return t.find(" " + s + " ") != std::string::npos || t.find(" " + s + "s ") != std::string::npos;
    };
    std::vector<std::pair<int, size_t>> sc;
    for (size_t i = 0; i < kStyles.size(); ++i) {
        int h = 0;
        for (auto al : kStyles[i].aliases)
            if (!al.empty() && has(al)) ++h;
        if (has(lc(std::string(kStyles[i].name)))) h += 2;
        if (h) sc.push_back({h, i});
    }
    std::ranges::sort(sc, std::greater<>{});
    if (sc.size() > 2) sc.resize(2);
    if (sc.empty()) {
        b.styles = {{0, 1.0}};
        b.style_defaulted = true;
    } else {
        double sum = 0;
        for (auto& [h, i] : sc) sum += h;
        for (auto& [h, i] : sc) b.styles.push_back({i, h / sum});
    }

    const bool roll = has("roll") || has("spin") || has("yaw"), ortho = has("turnaround") || has("orthographic") || has("ortho") || has("views"),
               anim = has("animation") || has("animated") || has("idle") || has("walk") || has("run") || has("jump") || has("attack");
    if (roll + ortho + anim == 1) b.sheet = roll ? "roll-spin" : ortho ? "turnaround" : "animation";

    const bool pixelish = kStyles[b.styles[0].idx].pixel;
    b.size = b.styles[0].idx == 1 ? 32 : pixelish ? 64 : 128;
    const std::regex px(R"((\d{2,3})\s*-?px)", std::regex::icase);
    if (std::smatch m; std::regex_search(text, m, px)) {
        int best = 64, bd = 1 << 30;
        for (int c : {32, 64, 128, 256})
            if (std::abs(c - std::stoi(m[1])) < bd) bd = std::abs(c - std::stoi(m[1])), best = c;
        b.size = best;
    }

    static const std::vector<std::string_view> kColors{"black", "white", "red", "orange", "yellow", "green", "cyan", "teal", "blue", "navy", "purple", "violet",
                                                       "magenta", "pink", "gold", "silver", "brown", "crimson", "charcoal", "grey", "gray"};
    std::vector<std::pair<size_t, std::string_view>> found;
    for (auto c : kColors)
        if (const auto p = t.find(" " + std::string(c) + " "); p != std::string::npos) found.push_back({p, c});
    std::ranges::sort(found);
    if (!found.empty()) {
        b.palette.clear();
        for (const auto& [p, c] : found) b.palette += (b.palette.empty() ? "" : ", ") + std::string(c);
    }

    for (const auto& act : kActs)
        if (has(act.name)) b.actions.emplace_back(act.name);
    if (b.actions.empty())
        for (const auto& act : kActs) b.actions.emplace_back(act.name);
    b.character = trim(text);
    return b;
}

// Optional: ask a local GGUF model (via llama.cpp's CLI) for one original character concept.
// Override the command with SPRITE_BOT_LLM_CMD using {model} and {prompt_file}; flags differ between llama.cpp versions.
std::string llm_expand(const std::string& model, const std::string& character) {
    const char* tmpl = std::getenv("SPRITE_BOT_LLM_CMD");
    std::string cmd = tmpl ? tmpl : R"(llama-cli -m "{model}" -f "{prompt_file}" -n 160 --temp 0.3 --no-display-prompt -no-cnv)";
    const auto pf = fs::temp_directory_path() / "sprite_bot_llm_prompt.txt";
    {
        std::ofstream f(pf);
        f << "Write ONE original game character concept in under 60 words for a sprite artist. Include the role, one signature silhouette shape, "
             "three dominant colors plus one accent, and a pose. Do not name any existing character, franchise or brand.\nBrief: "
          << character << "\nConcept:";
    }
    replace_all(cmd, "{model}", model);
    replace_all(cmd, "{prompt_file}", pf.string());
    auto out = trim(run_all(cmd));
    if (const auto p = out.find("\n\n"); p != std::string::npos) out.resize(p);
    if (out.size() > 500) out.resize(500);
    return out;
}

std::string build_prompt(const Brief& b, const std::string& facing, const std::string& angles, bool for3d = false) {
    const bool want_ortho = b.sheet == "turnaround" || b.sheet == "all";
    const bool want_anim = b.sheet == "animation" || b.sheet == "all";
    const bool want_roll = b.sheet == "roll-spin" || b.sheet == "all";
    bool any_pixel = false, any_painted = false;
    for (const auto& p : b.styles) (kStyles[p.idx].pixel ? any_pixel : any_painted) = true;

    std::string s = std::format("ROLE\n{}\n\nBRIEF\n- Character (original): {}\n- Palette: {}\n- Sheet: {}\n- Sprite height: {} px\n- Facing: {}\n\n",
                                kRole, b.character, b.palette, b.sheet, b.size, facing);
    s += std::format("ORIGINALITY RULE\n{}\n\nSTYLE BLEND (the dominant style governs line weight, palette size and shading; others add accents)\n", kOriginality);
    for (const auto& p : b.styles) s += std::format("- {:.0f}% {}: {}\n", p.w * 100, kStyles[p.idx].name, kStyles[p.idx].desc);
    s += std::format("\nICONIC DESIGN RULES\n{}\n\nTECHNIQUE\n", kIconic);
    if (any_pixel) s += std::string(kTechPixel) + "\n";
    if (any_painted) s += std::string(kTechPainted) + "\n";
    s += "\nANIMATION\n- Anticipation, action, follow-through, held key poses, seamless loops.\n";
    if (want_anim) {
        s += "- Frame guide:";
        for (const auto& act : kActs)
            if (std::ranges::find(b.actions, std::string(act.name)) != b.actions.end()) s += std::format(" {} {};", act.name, act.frames);
        s += "\n";
    }
    if (want_roll) s += std::format("- Ships and flyers: a TRUE roll about the nose axis (not a 2D rotation) at {} degrees, plus yaw steps.\n", angles);
    s += std::format("\nCONSISTENCY LOCK\n{}\n\nLAYOUT\n", kConsistency);
    if (want_ortho) s += "- Turnaround: TOP | BOTTOM | FRONT / BACK | LEFT | RIGHT, orthographic.\n";
    if (want_anim) s += "- Animation: one labeled row per action.\n";
    if (want_roll) s += "- Roll/spin: angle labels under each frame.\n";
    if (for3d)
        s += "\n3D-CONVERSION REFERENCE (for image-to-3D tools)\n"
             "- A-pose or T-pose, hands open, limbs clear of the torso.\n"
             "- Flat, even lighting; no cast shadows, motion blur, glow or effects over the body.\n"
             "- Plain neutral background; one character per image.\n"
             "- Identical scale, proportions and pose in FRONT, LEFT, BACK and RIGHT; deliver them as four separate clean images if the generator allows.\n"
             "- No props that hide the silhouette; keep weapons held away from the body.\n";
    s += std::format("Minimal text, no watermarks, one polished sheet per request.\n\nQUALITY GATE\n{}\n", kQualityGate);
    return s;
}

int cmd_prompt(const Args& a) {
    std::string brief = a.str("brief");
    if (brief.empty())
        for (const auto& p : a.pos) brief += (brief.empty() ? "" : " ") + p;
    std::string character = a.str("character", a.str("ship"));
    if (brief.empty() && character.empty())
        return fail("usage: prompt \"free-text brief\" | --character \"...\"  [--style \"name:0.7,name:0.3\"] [--palette ..] [--sheet turnaround|animation|roll-spin|all]\n"
                    "       [--size 32|64|128|256] [--facing right] [--angles 0,45,..] [--actions idle,walk,..] [--llm [--model file.gguf]] [--out file]");
    Brief b = heuristics(brief + " " + character);
    if (!character.empty()) b.character = character;
    else b.character = brief;

    if (const auto s = a.str("style"); !s.empty()) {
        std::string err;
        auto st = parse_styles(s, err);
        if (!err.empty()) return fail(err);
        b.styles = st;
        b.style_defaulted = false;
    }
    if (const auto v = a.str("palette"); !v.empty()) b.palette = v;
    if (const auto v = a.str("sheet"); !v.empty()) {
        if (v != "turnaround" && v != "animation" && v != "roll-spin" && v != "all") return fail("--sheet must be turnaround, animation, roll-spin or all");
        b.sheet = v;
    }
    if (a.opt.contains("for-3d") && a.str("sheet").empty()) b.sheet = "turnaround";
    if (a.num("size", 0)) b.size = a.num("size", 64);
    if (const auto v = a.str("actions"); !v.empty()) b.actions = split(v, ',');

    std::string how = "offline heuristics (no model)";
    if (a.opt.contains("llm")) {
        const char* envm = std::getenv("SPRITE_BOT_MODEL");
        const std::string model = a.str("model", envm ? envm : "");
        if (model.empty() || !fs::exists(model)) std::cerr << "note: no model file found (--model or SPRITE_BOT_MODEL); using heuristics. See: sprite-bot weights\n";
        else if (auto out = llm_expand(model, b.character); !out.empty()) {
            b.character = out;
            how = "local model " + fs::path(model).filename().string();
        } else std::cerr << "note: the model produced no output (check llama-cli and SPRITE_BOT_LLM_CMD); using heuristics\n";
    }

    std::string angles;
    for (const auto& s : split(a.str("angles", "0,45,90,135,180,225,270,315"), ',')) angles += (angles.empty() ? "" : ", ") + s;
    const auto facing = a.str("facing", "right");
    const auto text = build_prompt(b, facing, angles, a.opt.contains("for-3d"));

    std::cerr << "assumptions: " << (b.style_defaulted ? "style defaulted to 16-bit arcade fighter; " : "") << "size " << b.size << " px, sheet " << b.sheet
              << ", palette " << b.palette << ", character text via " << how << "\n";
    if (const auto out = a.str("out"); !out.empty()) {
        std::ofstream(out) << text;
        std::cout << "wrote " << out << '\n';
    } else {
        std::cout << text;
    }
    return 0;
}

// ---------- character library (library/characters.json) ----------
Brief brief_from_entry(const ojson& e) {
    Brief b;
    for (const auto& st : e.value("styles", ojson::array()))
        if (auto i = find_style(st.value("name", ""))) b.styles.push_back({*i, st.value("weight", 1.0)});
    if (b.styles.empty()) b.styles = {{0, 1.0}};
    b.character = e.value("character", "");
    b.palette = e.value("palette", "art director's choice");
    b.sheet = e.value("sheet", "all");
    b.size = e.value("size", 64);
    for (const auto& act : kActs) b.actions.emplace_back(act.name);
    return b;
}

int cmd_library(const Args& a) {
    const fs::path lib = a.str("lib", "library/characters.json");
    const std::string sub = a.pos.empty() ? "list" : a.pos[0];
    ojson db = ojson::array();
    if (fs::exists(lib)) {
        std::ifstream f(lib);
        try {
            db = ojson::parse(f);
        } catch (const std::exception&) {
            return fail("bad JSON in " + lib.string());
        }
    } else if (sub != "add") {
        return fail("no library at " + lib.string() + " (run from the repo root or pass --lib)");
    }
    auto find = [&](const std::string& id) -> ojson* {
        for (auto& e : db)
            if (e.value("id", "") == id) return &e;
        return nullptr;
    };
    const std::string angles = a.str("angles", "0, 45, 90, 135, 180, 225, 270, 315");
    if (sub == "list") {
        for (const auto& e : db) {
            std::string st;
            for (const auto& x : e.value("styles", ojson::array())) st += (st.empty() ? "" : " + ") + x.value("name", "") + std::format(" {:.0f}%", x.value("weight", 1.0) * 100);
            std::cout << std::format("{:<18} {} | {}\n", e.value("id", ""), e.value("archetype", ""), st);
        }
        std::cout << std::format("\n{} characters in {}\n", db.size(), lib.string());
        return 0;
    }
    if ((sub == "show" || sub == "prompt") && a.pos.size() > 1) {
        const auto* e = find(a.pos[1]);
        if (!e) return fail("no character '" + a.pos[1] + "' (try: library list)");
        if (sub == "show") {
            std::cout << e->dump(2) << '\n';
            return 0;
        }
        std::cout << build_prompt(brief_from_entry(*e), a.str("facing", "right"), angles, a.opt.contains("for-3d"));
        return 0;
    }
    if (sub == "add" && a.pos.size() > 1) {
        const auto id = a.pos[1];
        if (find(id)) return fail("'" + id + "' already exists");
        std::string text = a.str("brief");
        for (size_t i = 2; i < a.pos.size(); ++i) text += (text.empty() ? "" : " ") + a.pos[i];
        if (text.empty()) return fail("usage: library add <id> \"free-text brief\" [--style ..] [--palette ..] [--image a.png,b.png] [--notes ..]");
        Brief b = heuristics(text);
        if (const auto s = a.str("style"); !s.empty()) {
            std::string err;
            auto st = parse_styles(s, err);
            if (!err.empty()) return fail(err);
            b.styles = st;
        }
        if (const auto v = a.str("palette"); !v.empty()) b.palette = v;
        ojson e;
        e["id"] = id;
        e["name"] = a.str("name", id);
        e["archetype"] = a.str("archetype", "");
        e["styles"] = ojson::array();
        for (const auto& p : b.styles) e["styles"].push_back({{"name", std::string(kStyles[p.idx].name)}, {"weight", std::round(p.w * 100) / 100}});
        e["palette"] = b.palette;
        e["size"] = b.size;
        e["sheet"] = b.sheet;
        e["character"] = b.character;
        e["images"] = split(a.str("image"), ',');
        e["notes"] = a.str("notes", "");
        db.push_back(e);
        fs::create_directories(lib.parent_path());
        std::ofstream(lib) << db.dump(2) << '\n';
        std::cout << std::format("added '{}' to {} ({} characters)\n", id, lib.string(), db.size());
        return 0;
    }
    if (sub == "gallery") {
        const fs::path out = a.str("out", (lib.parent_path() / "index.html").string());
        const fs::path dir = out.has_parent_path() ? out.parent_path() : fs::path(".");
        auto esc = [](const std::string& t) {
            std::string r;
            for (char c : t) switch (c) {
                    case '&': r += "&amp;"; break;
                    case '<': r += "&lt;"; break;
                    case '>': r += "&gt;"; break;
                    case '"': r += "&quot;"; break;
                    default: r += c;
                }
            return r;
        };
        std::string h =
            "<!doctype html><html lang=\"en\"><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>Character library</title>"
            "<style>:root{color-scheme:light dark}body{font:15px/1.45 system-ui,sans-serif;margin:0 auto;padding:16px;max-width:1100px}"
            ".g{display:grid;grid-template-columns:repeat(auto-fill,minmax(260px,1fr));gap:14px}.c{border:1px solid #8884;border-radius:12px;padding:12px}"
            ".c h2{margin:.1em 0;font-size:1.05em}.m{opacity:.7;font-size:13px}.im{display:grid;grid-template-columns:1fr 1fr;gap:6px;margin:8px 0}"
            ".im img{width:100%;image-rendering:pixelated;border-radius:8px;background:#8882}code{font-size:12px;word-break:break-all}</style>"
            "<h1>Character library</h1><div class=\"g\">";
        for (const auto& e : db) {
            std::string st;
            for (const auto& x : e.value("styles", ojson::array())) st += (st.empty() ? "" : " + ") + x.value("name", "") + std::format(" {:.0f}%", x.value("weight", 1.0) * 100);
            h += "<div class=\"c\"><h2>" + esc(e.value("name", e.value("id", ""))) + "</h2><div class=\"m\">" + esc(e.value("archetype", "")) + " | " + esc(st) + "</div>";
            std::string imgs;
            for (const auto& im : e.value("images", ojson::array())) {
                std::error_code ec;
                const auto rel = fs::relative(fs::absolute(im.get<std::string>()), fs::absolute(dir), ec);
                imgs += "<img loading=\"lazy\" alt=\"\" src=\"" + esc((ec ? fs::path(im.get<std::string>()) : rel).generic_string()) + "\">";
            }
            if (!imgs.empty()) h += "<div class=\"im\">" + imgs + "</div>";
            h += "<p>" + esc(e.value("character", "")) + "</p><div class=\"m\">palette: " + esc(e.value("palette", "")) + " | " + std::to_string(e.value("size", 64)) + " px | sheet: " + esc(e.value("sheet", "")) + "</div>";
            if (!e.value("notes", "").empty()) h += "<div class=\"m\">" + esc(e.value("notes", "")) + "</div>";
            h += "<code>sprite-bot library prompt " + esc(e.value("id", "")) + "</code></div>";
        }
        h += "</div></html>\n";
        if (out.has_parent_path()) fs::create_directories(out.parent_path());
        std::ofstream(out) << h;
        std::cout << std::format("wrote {} ({} characters)\n", out.string(), db.size());
        return 0;
    }
    return fail("usage: library list | gallery | show <id> | prompt <id> [--for-3d] | add <id> \"brief\" [--image a.png,b.png]  [--lib file]");
}

int cmd_styles(const Args&) {
    int i = 1;
    for (const auto& s : kStyles) {
        std::string al;
        for (auto x : s.aliases)
            if (!x.empty()) al += (al.empty() ? "" : ", ") + std::string(x);
        std::cout << std::format("{:>2}. {}\n    {}\n    aliases: {}\n", i++, s.name, s.desc, al);
    }
    std::cout << "\nBlend with weights: --style \"16-bit arcade fighter:0.7, cel-shaded anime action:0.3\" (or numbers: \"1:0.7,5:0.3\")\n";
    return 0;
}

// ---------- weights: verify a GGUF file, or explain how to get one ----------
int cmd_weights(const Args& a) {
    const char* envm = std::getenv("SPRITE_BOT_MODEL");
    const std::string path = !a.pos.empty() ? a.pos[0] : (envm ? envm : "");
    if (path.empty()) {
        std::cout << "No model path given. The offline model is optional; heuristics work without it.\n\n"
                     "1. Build llama.cpp:   scripts/build_llama.sh   (provides the llama-cli binary)\n"
                     "2. Get weights:       scripts/fetch_weights.sh [hf-repo] [file.gguf]   (small instruct GGUF, 0.5B-3B, q4)\n"
                     "3. Point the tool at it:  export SPRITE_BOT_MODEL=$PWD/models/<file>.gguf\n"
                     "4. Use it:            sprite-bot prompt \"storm brawler, anime, purple\" --llm\n\n"
                     "Check the license on the model's Hugging Face page before commercial use.\n"
                     "If your llama.cpp build uses different flags, set SPRITE_BOT_LLM_CMD (placeholders: {model}, {prompt_file}).\n";
        return 0;
    }
    std::error_code ec;
    if (!fs::exists(path, ec)) return fail("model file not found: " + path);
    std::ifstream f(path, std::ios::binary);
    char magic[4] = {};
    f.read(magic, 4);
    const bool gguf = f.gcount() == 4 && std::memcmp(magic, "GGUF", 4) == 0;
    std::cout << std::format("{}\n  size: {:.1f} MB\n  format: {}\n", path, static_cast<double>(fs::file_size(path)) / 1e6, gguf ? "GGUF (valid header)" : "NOT a GGUF file");
    const std::string cli = run_first_line("llama-cli --version");
    std::cout << std::format("  llama-cli: {}\n", cli.empty() ? "not found on PATH (see scripts/build_llama.sh)" : cli);
    return gguf ? 0 : 1;
}

int usage() {
    std::cout << "sprite-bot: sprite sheet, GLB and prompt toolkit (C++20)\n\n"
                 "  slice  <sheet.png> --cols N --rows N [--out DIR]\n"
                 "  pack   <f1.png> <f2.png> ... [--cols N] [--out sheet.png]\n"
                 "  atlas  <sheet.png> --cols N --rows N [--fps N] [--out file.json]\n"
                 "  glb    <model.glb>\n"
                 "  prompt \"free-text brief\" [--style \"name:0.7,name:0.3\"] [--sheet ...] [--size N] [--llm] [--out file]   style-blended master prompt\n"
                 "  library list|gallery|show|prompt|add   your character library (library/characters.json); add --for-3d to prompt\n"
                 "  styles                       list the 10 styles (blend them with weights)\n"
                 "  weights [model.gguf]         verify offline model weights / how to get them\n"
                 "  rig    humanoid|dragon|image|concept|video|cameras|2d\n"
                 "  doctor                       check Python/Blender/GPU against each tool's stated needs\n"
                 "  plan   [asset] [--engine godot|unity] [--emit pipeline.sh]   the whole process\n"
                 "  verify <model.glb>           skeleton, Mixamo bone mapping, clip durations\n"
                 "  bake   <sheet.png> --cols N --rows N [--fps N]   slice + atlas in one step\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string cmd = argv[1];
    const Args args = Args::parse(argc, argv);
    const std::map<std::string, std::function<int(const Args&)>> table{
        {"slice", cmd_slice}, {"pack", cmd_pack}, {"atlas", cmd_atlas}, {"glb", cmd_glb}, {"prompt", cmd_prompt}, {"rig", cmd_rig}, {"styles", cmd_styles}, {"library", cmd_library}, {"weights", cmd_weights}, {"doctor", cmd_doctor}, {"plan", cmd_plan}, {"verify", cmd_verify}, {"bake", cmd_bake}};
    if (auto it = table.find(cmd); it != table.end()) return it->second(args);
    if (cmd == "help" || cmd == "--help") return usage();
    return fail("unknown command '" + cmd + "' (try: sprite-bot help)");
}
