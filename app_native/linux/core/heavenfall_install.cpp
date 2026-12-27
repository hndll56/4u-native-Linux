#include "core/heavenfall_install.h"

#include <dlfcn.h>
#include <unistd.h>

#include <fstream>
#include <vector>

#include "core/profiles.h"
#include "core/kv_file.h"
#include "core/process.h"

namespace linux_port {
namespace fs = std::filesystem;
namespace {

constexpr const char* kPrevious = "_HeavenfallBeta.previous";
constexpr const char* kByHand = "_HeavenfallBeta.user-backup";
constexpr const char* kMarker = ".installed-by-launcher";
constexpr const char* kLib = "mh4u_code_native.so";
constexpr const char* kId = "mh4u_code_native.id";

// FNV-1a 64: names builds and notices changed files (not a defence against a forger).
uint64_t Hash(const std::string& data, uint64_t h = 1469598103934665603ull) {
    for (unsigned char c : data) h = (h ^ c) * 1099511628211ull;
    return h;
}

std::string Hex(uint64_t v) {
    static const char digits[] = "0123456789abcdef";
    std::string s(16, '0');
    for (int i = 15; i >= 0; --i, v >>= 4) s[i] = digits[v & 15];
    return s;
}

std::string FileHash(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    uint64_t h = Hash("");
    std::vector<char> buf(1 << 16);
    while (in.read(buf.data(), buf.size()) || in.gcount()) h = Hash({buf.data(), size_t(in.gcount())}, h);
    return Hex(h);
}

// Every file the build reads from a mod: its code and all of its RomFS packs (recomp.json holds their SHA-1).
std::string ModHash(const fs::path& mod) {
    std::string all;
    for (const char* f : {"exefs/code.bin", "exheader.bin", "recomp.json"}) all += FileHash(mod / f) + " ";
    return Hex(Hash(all));
}

// Size and time: the dumps are gigabytes.
std::string Stamp(const fs::path& file) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    const auto time = fs::last_write_time(file, ec);
    return file.string() + "|" + std::to_string(size) + "|" + std::to_string(time.time_since_epoch().count());
}

fs::path ModsDir(const fs::path& user) { return user / "load" / "mods"; }

KeyValues Current(const fs::path& profile) {
    KeyValues kv;
    std::string error;
    ReadKv(profile / "heavenfall" / "current.ini", &kv, &error);
    return kv;
}

// The build recorded in `kv` checked against the mod folder `mod`.
std::string Mismatch(const KeyValues& kv, const fs::path& profile, const fs::path& mod) {
    auto get = [&](const char* k) {
        auto it = kv.find(k);
        return it == kv.end() ? std::string() : it->second;
    };
    if (get("key").empty()) return "Heavenfall has not been installed for this game";
    const fs::path build = profile / "heavenfall" / "builds" / get("key");
    std::error_code ec;
    if (!fs::is_regular_file(mod / "exefs" / "code.bin", ec)) return "the mod's files are missing";
    if (ModHash(mod) != get("mod_hash")) return "the mod's files are not the ones its code was built from";
    if (!fs::is_regular_file(build / kId, ec) || FileHash(build / kLib) != get("lib_hash"))
        return "the mod's code library is missing or damaged";
    if (std::string bad = CheckCodeLibrary(build / kLib); !bad.empty()) return bad;
    return {};
}

// The library loads, and says it holds the mod's code past the game's data if recomp.json names some.
std::string Unusable(const fs::path& lib, const fs::path& mod) {
    if (std::string bad = CheckCodeLibrary(lib); !bad.empty()) return bad;
    void* handle = ::dlopen(lib.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) return std::string("the built library does not load: ") + ::dlerror();
    const auto* size = static_cast<const uint32_t*>(::dlsym(handle, "rc_ext_size"));
    std::string bad;
    std::error_code ec;
    if (fs::exists(mod / "recomp.json", ec) && (!size || !*size))
        bad = "the built library does not contain the code recomp.json names";
    ::dlclose(handle);
    return bad;
}

}  // namespace

HeavenfallInstaller::~HeavenfallInstaller() {
    Cancel();
    Wait();
}

void HeavenfallInstaller::Wait() {
    if (thread_.joinable()) thread_.join();
}

HfInstallStatus HeavenfallInstaller::Status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

void HeavenfallInstaller::Stage(int step, const char* text) {
    Line(std::string("[heavenfall] ") + text);
    std::lock_guard lock(mutex_);
    status_.step = step;
    status_.stage = text;
}

void HeavenfallInstaller::Line(const std::string& line) {
    std::lock_guard lock(mutex_);
    status_.log.push_back(line);
    if (status_.log.size() > 200) status_.log.pop_front();
}

bool HeavenfallInstaller::Start(HfInstallRequest request) {
    {
        std::lock_guard lock(mutex_);
        if (status_.state == HfState::Running) return false;
        status_ = {};
        status_.state = HfState::Running;
    }
    Wait();
    cancel_ = false;
    thread_ = std::thread([this, request = std::move(request)] {
        const fs::path staging = request.profile_dir / "heavenfall" / ("staging-" + std::to_string(::getpid()));
        std::string message, error;
        bool ok = false;
        try {
            ok = Run(request, staging, &message, &error);
        } catch (const std::exception& e) {
            error = e.what();
        }
        std::error_code ec;
        fs::remove_all(staging, ec);  // (holds links to other mods: remove_all does not follow them)
        std::lock_guard lock(mutex_);
        status_.message = message;
        status_.error = ok ? "" : cancel_ ? "cancelled" : error;
        status_.state = ok ? HfState::Done : cancel_ ? HfState::Cancelled : HfState::Failed;
    });
    return true;
}

bool HeavenfallInstaller::Run(const HfInstallRequest& q, const fs::path& staging, std::string* message,
                              std::string* error) {
    auto fail = [&](const std::string& why) {
        *error = why;
        return false;
    };
    auto run = [&](std::vector<std::string> args, std::string* out = nullptr) {
        return RunProcess(std::move(args), cancel_,
                          [&](const std::string& l) {
                              if (out) *out = l;
                              Line(l);
                          },
                          q.log_file, error);
    };
    std::error_code ec;
    if (!q.log_file.empty()) std::ofstream(q.log_file, std::ios::trunc);
    if (!fs::is_regular_file(q.rom, ec) || !fs::is_regular_file(q.update, ec))
        return fail("Heavenfall needs your base game and update dumps (Set Up Game)");

    Stage(1, "Checking the Heavenfall source");
    HeavenfallSource source = LoadHeavenfallSource(q.source_root);
    if (!source.valid() || q.check_upstream) {
        std::string note;
        const SyncResult result = SyncHeavenfallSource(q.source_root, &note, q.url);
        Line(note);
        if (result == SyncResult::Failed && !source.valid()) return fail(note);
        if (result == SyncResult::Offline || result == SyncResult::Failed) *message = "Using the installed release. " + note;
        source = LoadHeavenfallSource(q.source_root, &note);
        if (!source.valid()) return fail("Heavenfall source: " + note);
    }
    if (cancel_) return false;

    Stage(2, "Checking dependencies");
    if (!run({q.python, "-c", "import zstandard"}))
        return fail("Python package 'zstandard' is missing (Arch: sudo pacman -S python-zstandard)");
    std::string tools_id;  // another launcher's recompiler or runtime needs another library
    if (!run({q.python, (q.tools / "build_game.py").string(), "--linux", "--print-id"}, &tools_id))
        return fail("cannot read the recompiler's id: " + *error);

    const fs::path mods = ModsDir(q.user_dir);
    const fs::path live = mods / kHeavenfallModName, previous = mods / kPrevious;
    fs::path staged_mod = staging / "user" / "load" / "mods" / kHeavenfallModName;
    std::string inputs = source.commit + tools_id + Stamp(q.rom) + Stamp(q.update);
    for (const std::string& a : BuildHeavenfallCliArgs(q.config, q.rom, "out")) inputs += "\n" + a;
    // Other code mods are part of the library too.
    for (const fs::directory_entry& e : fs::directory_iterator(mods, fs::directory_options::skip_permission_denied, ec)) {
        const std::string name = e.path().filename().string();
        if (name[0] != '.' && name[0] != '_' && name != kHeavenfallModName && e.is_directory(ec))
            inputs += "\n" + name + " " + ModHash(e.path()) + FileHash(e.path() / "exefs/code.ips") +
                      FileHash(e.path() / "code.ips");
    }
    // Other mods' order; not Heavenfall's own line, which this installer and the launch gate rewrite.
    std::ifstream order(mods / "load_order.txt");
    for (std::string line; std::getline(order, line);) {
        if (line.find(kHeavenfallModName) == std::string::npos && line.rfind("# Managed", 0) != 0) inputs += "\n" + line;
    }
    const std::string key = Hex(Hash(inputs));
    const KeyValues have = Current(q.profile_dir);
    if (auto it = have.find("key"); it != have.end() && it->second == key && Mismatch(have, q.profile_dir, live).empty()) {
        if (!SetHeavenfallInLoadOrder(q.user_dir, q.config.enabled, error)) return false;
        if (message->empty()) *message = "Heavenfall " + source.tag + " is already installed and verified.";
        return true;
    }

    Stage(3, "Making the mod from your game");
    fs::remove_all(staging, ec);
    fs::create_directories(staged_mod, ec);
    if (ec) return fail("cannot create " + staged_mod.string() + ": " + ec.message());
    HeavenfallConfig config = q.config;
    config.update_rom_path = q.update.string();
    std::vector<std::string> cli = {"env", "-C", source.path.string(), "PYTHONDONTWRITEBYTECODE=1", q.python, "-u"};
    for (const std::string& a : BuildHeavenfallCliArgs(config, fs::absolute(q.rom), fs::absolute(staged_mod))) cli.push_back(a);
    if (!run(cli)) return false;
    for (const char* f : {"exefs/code.bin", "exheader.bin", "recomp.json"}) {
        if (!fs::is_regular_file(staged_mod / f, ec) || fs::file_size(staged_mod / f, ec) == 0)
            return fail(std::string("Heavenfall did not produce ") + f);
    }

    Stage(4, "Compiling the game code with Heavenfall (this takes a while)");
    const fs::path staged_mods = staged_mod.parent_path();
    for (const fs::directory_entry& e : fs::directory_iterator(mods, ec)) {
        const std::string name = e.path().filename().string();
        if (name[0] != '.' && name[0] != '_' && name != kHeavenfallModName && e.is_directory(ec))
            fs::create_directory_symlink(fs::absolute(e.path()), staged_mods / name, ec);
    }
    if (fs::exists(mods / "load_order.txt", ec)) fs::copy_file(mods / "load_order.txt", staged_mods / "load_order.txt", ec);
    if (!SetHeavenfallInLoadOrder(staging / "user", true, error)) return false;
    std::vector<std::string> build = {q.python, "-u", (q.tools / "build_game.py").string(), "--linux",
                                      "--dump", q.update.string(), "--out", (staging / "work").string(),
                                      "--mods", (staging / "user").string()};
    if (!q.compiler.empty()) build.insert(build.end(), {"--cc", q.compiler});
    if (q.fetch_compiler) build.push_back("--fetch-compiler");
    if (!q.object_cache.empty()) build.insert(build.end(), {"--object-cache", q.object_cache.string()});
    if (!run(build)) return false;

    if (!std::ofstream(staged_mod / kMarker)) return fail("cannot mark the staged mod");

    Stage(5, "Verifying the built code");
    const fs::path built = staging / "work" / "recomp" / "linux";
    if (std::string bad = Unusable(built / kLib, staged_mod); !bad.empty()) return fail(bad);
    if (!fs::is_regular_file(built / kId, ec)) return fail("the recompiler made no library id");
    if (cancel_) return false;

    Stage(6, "Activating");
    const fs::path builds = q.profile_dir / "heavenfall" / "builds", build_dir = builds / key;
    const std::string old_key = have.count("key") ? have.at("key") : "";
    fs::create_directories(builds, ec);
    // A rebuild under the same key (a damaged install) must not be read half written: current.ini refers to it
    // by hash, so a crash here leaves "not installed", never a wrong library.
    fs::remove_all(build_dir, ec);
    fs::create_directory(build_dir, ec);
    for (const char* f : {kLib, kId}) {
        fs::rename(built / f, build_dir / f, ec);
        if (ec) return fail("cannot keep the built library: " + ec.message());
    }
    const KeyValues next = {{"key", key},
                            {"tag", source.tag},
                            {"commit", source.commit},
                            {"mod_hash", ModHash(staged_mod)},
                            {"lib_hash", FileHash(build_dir / kLib)}};
    fs::create_directories(mods, ec);
    const bool had = fs::exists(live, ec);
    const bool by_hand = had && !HeavenfallIsManaged(q.user_dir);
    if (had) {
        const fs::path to = by_hand ? mods / kByHand : previous;
        if (by_hand && fs::exists(to, ec)) return fail("move " + to.string() + " away first");
        fs::remove_all(previous, ec);
        fs::rename(live, to, ec);
        if (ec) return fail("cannot set the old mod aside: " + ec.message());
    }
    const fs::path aside = by_hand ? mods / kByHand : previous;
    auto roll_back = [&](const std::string& why) {
        std::error_code e;
        fs::remove_all(live, e);
        if (had) fs::rename(aside, live, e);
        return fail(why);
    };
    fs::rename(staged_mod, live, ec);  // (EXDEV if the save folder is on another disk than the profile)
    if (ec) {
        ec.clear();
        fs::copy(staged_mod, live, fs::copy_options::recursive, ec);
        if (ec) return roll_back("cannot install the mod: " + ec.message());
    }
    std::string why;
    if (!SetHeavenfallInLoadOrder(q.user_dir, q.config.enabled, &why) ||
        !WriteKv(q.profile_dir / "heavenfall" / "current.ini", next, &why))
        return roll_back(why);
    for (const fs::directory_entry& e : fs::directory_iterator(builds, ec)) {
        const std::string name = e.path().filename().string();
        if (name != key && name != old_key) fs::remove_all(e.path(), ec);
    }
    const std::string done = "Heavenfall " + source.tag + " installed and verified.";
    *message = message->empty() ? done : done + " " + *message;
    Line("[heavenfall] " + done + " library: " + (build_dir / kLib).string());
    return true;
}

bool HeavenfallIsManaged(const fs::path& user) {
    std::error_code ec;
    return fs::is_regular_file(ModsDir(user) / kHeavenfallModName / kMarker, ec);
}

void RecoverHeavenfall(const fs::path& profile, const fs::path& user) {
    std::error_code ec;
    const fs::path mods = ModsDir(user), live = mods / kHeavenfallModName, previous = mods / kPrevious;
    const KeyValues kv = Current(profile);
    if (!kv.count("key") || !fs::is_directory(previous, ec)) return;
    // Interrupted between moving the mods and writing current.ini: the set-aside mod is the recorded one.
    if (!Mismatch(kv, profile, live).empty() && Mismatch(kv, profile, previous).empty()) {
        fs::remove_all(live, ec);
        fs::rename(previous, live, ec);
    }
}

HfLaunch CheckHeavenfall(const fs::path& profile, const fs::path& user) {
    HfLaunch out;
    const KeyValues kv = Current(profile);
    out.reason = Mismatch(kv, profile, ModsDir(user) / kHeavenfallModName);
    out.active = out.reason.empty();
    if (out.active) out.code_lib = profile / "heavenfall" / "builds" / kv.at("key") / kLib;
    return out;
}

HfLaunch PrepareHeavenfallLaunch(const HeavenfallConfig& config, const fs::path& profile, const fs::path& user) {
    RecoverHeavenfall(profile, user);
    HfLaunch out = CheckHeavenfall(profile, user);
    if (!config.enabled) out = {false, {}, "Heavenfall is turned off"};
    // Only a folder this installer made is switched; off unless it and its library verify.
    if (HeavenfallIsManaged(user)) {
        std::string error;
        if (!SetHeavenfallInLoadOrder(user, out.active, &error)) out = {false, {}, error};
    }
    ApplyHeavenfallRuntimeEnv(config, out.active);
    return out;
}

}  // namespace linux_port
