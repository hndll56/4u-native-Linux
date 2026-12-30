#include "core/heavenfall_install.h"

#include <dlfcn.h>
#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <vector>

#include "core/profiles.h"
#include "core/file_ops.h"
#include "core/kv_file.h"
#include "core/python_env.h"
#include "core/process.h"

namespace linux_port {
namespace fs = std::filesystem;
namespace {

constexpr const char* kPrevious = "_HeavenfallBeta.previous";
constexpr const char* kByHand = "_HeavenfallBeta.user-backup";
constexpr const char* kMarker = ".installed-by-launcher";
constexpr const char* kIncoming = "_HeavenfallBeta.incoming";
constexpr const char* kOlder = "_HeavenfallBeta.older";
constexpr const char* kJournal = "activation.ini";
constexpr const char* kOrderCopy = "activation.load_order";
constexpr const char* kFormat = "2";  // of current.ini: 2 fingerprints every code file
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

// Every file the build reads from a mod (tools/code_mods.py: CODE_FILES, exheader.bin, recomp.json, which holds its
// packs' SHA-1). Returns "" when the mod has no code.
std::string CodeInputs(const fs::path& mod) {
    std::string all;
    std::error_code ec;
    for (const char* f : {"exefs/code.bin", "exefs/code.ips", "exefs/code.bps", "code.bin", "code.ips", "code.bps",
                          "exheader.bin", "recomp.json"}) {
        if (fs::is_regular_file(mod / f, ec)) all += std::string(f) + "=" + FileHash(mod / f) + " ";
    }
    return all;
}

std::string ModHash(const fs::path& mod) { return Hex(Hash(CodeInputs(mod))); }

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

std::string Get(const KeyValues& kv, const char* k) {
    auto it = kv.find(k);
    return it == kv.end() ? std::string() : it->second;
}

fs::path BuildDir(const KeyValues& kv, const fs::path& profile) {
    return profile / "heavenfall" / "builds" / (Get(kv, "build").empty() ? Get(kv, "key") : Get(kv, "build"));
}

// The build recorded in `kv` checked against the mod folder `mod` and the other mods beside it.
std::string Mismatch(const KeyValues& kv, const fs::path& profile, const fs::path& mod) {
    if (Get(kv, "key").empty()) return "Heavenfall has not been installed for this game";
    if (Get(kv, "format") != kFormat) return "Heavenfall was built by an older launcher: update Heavenfall";
    const fs::path build = BuildDir(kv, profile);
    std::error_code ec;
    if (!fs::is_regular_file(mod / "exefs" / "code.bin", ec)) return "the mod's files are missing";
    if (ModHash(mod) != Get(kv, "mod_hash")) return "the mod's files are not the ones its code was built from";
    if (CodeModsFingerprint(mod.parent_path()) != Get(kv, "others_hash"))
        return "another code mod was added, changed or removed: update Heavenfall";
    if (!fs::is_regular_file(build / kId, ec) || FileHash(build / kLib) != Get(kv, "lib_hash"))
        return "the mod's code library is missing or damaged";
    if (std::string bad = CheckCodeLibrary(build / kLib); !bad.empty()) return bad;
    return {};
}

// Finishes (current.ini already names the new build) or undoes an activation that was cut short. The journal is
// removed only when that succeeded, so a failure is tried again.
bool FinishActivation(const fs::path& profile) {
    const fs::path hf = profile / "heavenfall", journal = hf / kJournal;
    std::error_code ec;
    if (!fs::exists(journal, ec)) return true;
    KeyValues j;
    std::string error;
    if (!ReadKv(journal, &j, &error) || Get(j, "build").empty()) return false;
    const fs::path mods = ModsDir(Get(j, "user")), live = mods / kHeavenfallModName;
    const fs::path previous = mods / kPrevious, older = mods / kOlder, aside = mods / Get(j, "aside");
    if (Get(Current(profile), "build") != Get(j, "build")) {
        // The new mod's marker names its build, so a repair that was itself cut short can run again: a mod that is
        // already back in place is never taken for the new one.
        std::string marked;
        std::ifstream(live / kMarker) >> marked;
        const bool is_new = marked == Get(j, "build");
        if (is_new) {
            if (Get(j, "had") == "true" && !fs::exists(aside, ec)) return false;
            fs::remove_all(live, ec);
            if (ec) return false;
        }
        if (Get(j, "had") == "true" && !fs::exists(live, ec) && fs::exists(aside, ec)) {
            fs::rename(aside, live, ec);
            if (ec) return false;
        }
        if (fs::exists(older, ec) && !fs::exists(previous, ec)) fs::rename(older, previous, ec);
        const fs::path order = mods / "load_order.txt";
        if (Get(j, "had_order") != "true") {
            fs::remove(order, ec);
        } else if (!CopyFileDurable(hf / kOrderCopy, order, &error)) {
            return false;
        }
        fs::remove_all(hf / "builds" / Get(j, "build"), ec);
    }
    fs::remove_all(older, ec);
    fs::remove_all(mods / kIncoming, ec);
    fs::remove(hf / kOrderCopy, ec);
    fs::remove(journal, ec);
    SyncDir(hf);
    return !ec;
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

// As tools/code_mods.py list_mods: load_order.txt's names first, then the rest by name; Heavenfall keeps its place
// (the end of the listed ones while it has none, where the installer puts it).
std::string CodeModsFingerprint(const fs::path& mods) {
    std::vector<std::string> names, order;
    std::vector<std::string> off;
    std::error_code ec;
    for (fs::directory_iterator it(mods, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        std::error_code e;
        if (name[0] != '.' && name[0] != '_' && name != kHeavenfallModName && it->is_directory(e)) names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    bool placed = false;
    std::ifstream in(mods / "load_order.txt");
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        line.erase(0, line.find_first_not_of(" \t"));
        const bool is_off = line.rfind("# off: ", 0) == 0;
        if (is_off) line = line.substr(7);
        else if (line.empty() || line[0] == '#') continue;
        if (line == kHeavenfallModName) {
            if (!placed) order.push_back(line), placed = true;
        } else if (std::find(names.begin(), names.end(), line) != names.end() &&
                   std::find(order.begin(), order.end(), line) == order.end()) {
            order.push_back(line);
            if (is_off) off.push_back(line);
        }
    }
    if (!placed) order.push_back(kHeavenfallModName);
    for (const std::string& n : names)
        if (std::find(order.begin(), order.end(), n) == order.end()) order.push_back(n);
    std::string all;
    bool any = false;
    for (const std::string& name : order) {
        if (name == kHeavenfallModName) {
            all += "[heavenfall]\n";
        } else if (std::find(off.begin(), off.end(), name) == off.end()) {
            if (const std::string inputs = CodeInputs(mods / name); !inputs.empty())
                all += name + " " + inputs + "\n", any = true;
        }
    }
    return any ? Hex(Hash(all)) : std::string();
}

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
    const fs::path hf = q.profile_dir / "heavenfall";
    const FileLock lock(hf / ".lock", false);
    if (!lock.held()) return fail("another Heavenfall installation is running for this game");
    if (!FinishActivation(q.profile_dir))
        return fail("an interrupted installation could not be repaired (free some disk space and try again)");
    // (left by runs whose process is gone)
    for (fs::directory_iterator it(hf, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        const int pid = name.rfind("staging-", 0) == 0 ? std::atoi(name.c_str() + 8) : 0;
        std::error_code e;
        if (pid > 0 && ::kill(pid, 0) != 0 && errno == ESRCH) fs::remove_all(it->path(), e);
    }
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

    Stage(2, "Checking the game files and dependencies");
    if (!run({q.python, (q.tools / "check_game.py").string(), "--dump", q.update.string(), "--base", q.rom.string(),
              "--heavenfall"}))
        return false;
    std::string python = q.python;
    if (!q.venv_dir.empty()) {
        if (!EnsurePythonEnv(q.python, q.venv_dir, source.path / "requirements.txt", cancel_,
                             [&](const std::string& l) { Line(l); }, q.log_file, &python, error))
            return false;
    } else if (!run({python, "-c", "import zstandard"})) {
        return fail("Python package 'zstandard' is missing");
    }
    std::string tools_id;  // another launcher's recompiler or runtime needs another library
    if (!run({q.python, (q.tools / "build_game.py").string(), "--linux", "--print-id"}, &tools_id))
        return fail("cannot read the recompiler's id: " + *error);

    const fs::path mods = ModsDir(q.user_dir);
    const fs::path live = mods / kHeavenfallModName, previous = mods / kPrevious;
    fs::path staged_mod = staging / "user" / "load" / "mods" / kHeavenfallModName;
    std::string inputs = source.commit + tools_id + Stamp(q.rom) + Stamp(q.update);
    for (const std::string& a : BuildHeavenfallCliArgs(q.config, q.rom, "out")) inputs += "\n" + a;
    const std::string others = CodeModsFingerprint(mods);  // (they are part of the library too)
    inputs += "\n" + others;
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
    std::vector<std::string> cli = {"env", "-C", source.path.string(), "PYTHONDONTWRITEBYTECODE=1", python, "-u"};
    for (const std::string& a : BuildHeavenfallCliArgs(config, fs::absolute(q.rom), fs::absolute(staged_mod))) cli.push_back(a);
    if (!run(cli)) return false;
    for (const char* f : {"exefs/code.bin", "exheader.bin", "recomp.json"}) {
        if (!fs::is_regular_file(staged_mod / f, ec) || fs::file_size(staged_mod / f, ec) == 0)
            return fail(std::string("Heavenfall did not produce ") + f);
    }

    Stage(4, "Compiling the game code with Heavenfall (this takes a while)");
    const fs::path staged_mods = staged_mod.parent_path();
    ec.clear();
    fs::create_directories(mods, ec);
    if (ec) return fail("cannot create " + mods.string() + ": " + ec.message());
    for (const fs::directory_entry& e : fs::directory_iterator(mods, ec)) {
        const std::string name = e.path().filename().string();
        std::error_code type;
        if (name[0] != '.' && name[0] != '_' && name != kHeavenfallModName && e.is_directory(type))
        {
            fs::create_directory_symlink(fs::absolute(e.path()), staged_mods / name, ec);
            if (ec) return fail("cannot link the mod " + name + " for the build: " + ec.message());
        }
    }
    if (ec) return fail("cannot list " + mods.string() + ": " + ec.message());
    if (fs::exists(mods / "load_order.txt", ec) &&
        !CopyFileDurable(mods / "load_order.txt", staged_mods / "load_order.txt", error))
        return false;
    if (!SetHeavenfallInLoadOrder(staging / "user", true, error)) return false;
    std::vector<std::string> build = {python, "-u", (q.tools / "build_game.py").string(), "--linux",
                                      "--dump", q.update.string(), "--out", (staging / "work").string(),
                                      "--mods", (staging / "user").string(), "--jobs-by-memory"};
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
    auto step = [&](const char* name) {
        if (q.checkpoint) q.checkpoint(name);
    };
    const fs::path builds = hf / "builds";
    fs::create_directories(builds, ec);
    if (ec) return fail("cannot create " + builds.string() + ": " + ec.message());
    // Always a new folder: the library in use is never removed before its replacement is active.
    std::string build_name = key;
    for (int n = 2; fs::exists(builds / build_name, ec); ++n) build_name = key + "-" + std::to_string(n);
    const fs::path build_dir = builds / build_name;
    const std::string old_build = BuildDir(have, q.profile_dir).filename().string();
    fs::create_directory(build_dir, ec);
    if (ec) return fail("cannot create " + build_dir.string() + ": " + ec.message());
    const fs::path incoming = mods / kIncoming;
    auto drop = [&](const std::string& why) {  // (before the journal: nothing live has changed)
        std::error_code e;
        fs::remove_all(build_dir, e);
        fs::remove_all(incoming, e);
        return fail(why);
    };
    for (const char* f : {kLib, kId}) {
        std::string why;
        if (!CopyFileDurable(built / f, build_dir / f, &why)) return drop(why);
    }
    const std::string mod_hash = ModHash(staged_mod);
    {
        std::string why;
        if (!WriteFileDurable(staged_mod / kMarker, build_name + "\n", &why)) return drop(why);
    }
    fs::remove_all(incoming, ec);
    fs::rename(staged_mod, incoming, ec);
    if (ec) {  // (EXDEV: the save folder is on another disk than the profile)
        fs::copy(staged_mod, incoming, fs::copy_options::recursive, ec);
        if (ec) return drop("cannot copy the mod: " + ec.message());
    }
    ::sync();
    const bool had = fs::exists(live, ec);
    const bool by_hand = had && !HeavenfallIsManaged(q.user_dir);
    if (by_hand && fs::exists(mods / kByHand, ec)) return drop("move " + (mods / kByHand).string() + " away first");
    const fs::path order = mods / "load_order.txt", aside = mods / (by_hand ? kByHand : kPrevious);
    const bool had_order = fs::exists(order, ec);
    std::string why;
    if (had_order && !CopyFileDurable(order, hf / kOrderCopy, &why)) return drop(why);
    if (!WriteKv(hf / kJournal,
                 {{"build", build_name},
                  {"user", fs::absolute(q.user_dir).string()},
                  {"aside", aside.filename().string()},
                  {"had", had ? "true" : "false"},
                  {"had_order", had_order ? "true" : "false"}},
                 &why))
        return drop(why);
    SyncDir(hf);
    auto roll_back = [&](const std::string& reason) {
        return fail(FinishActivation(q.profile_dir) ? reason : reason + " (it will be repaired at the next start)");
    };
    step("journal");
    if (had) {
        if (!by_hand && fs::exists(previous, ec)) {
            fs::remove_all(mods / kOlder, ec);
            fs::rename(previous, mods / kOlder, ec);
            if (ec) return roll_back("cannot set the older mod aside: " + ec.message());
        }
        fs::rename(live, aside, ec);
        if (ec) return roll_back("cannot set the old mod aside: " + ec.message());
    }
    step("old-aside");
    fs::rename(incoming, live, ec);
    if (ec) return roll_back("cannot install the mod: " + ec.message());
    SyncDir(mods);
    step("mod-live");
    if (!SetHeavenfallInLoadOrder(q.user_dir, q.config.enabled, &why)) return roll_back(why);
    step("order");
    const KeyValues next = {{"format", kFormat},         {"key", key},
                            {"build", build_name},       {"tag", source.tag},
                            {"commit", source.commit},   {"mod_hash", mod_hash},
                            {"others_hash", others},     {"lib_hash", FileHash(build_dir / kLib)}};
    if (!WriteKv(hf / "current.ini", next, &why)) return roll_back(why);  // (the commit)
    SyncDir(hf);
    step("committed");
    if (!FinishActivation(q.profile_dir)) Line("[heavenfall] cleanup will finish at the next start");
    for (const fs::directory_entry& e : fs::directory_iterator(builds, ec)) {
        const std::string name = e.path().filename().string();
        if (name != build_name && name != old_build) fs::remove_all(e.path(), ec);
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
    if (!fs::is_directory(profile / "heavenfall", ec)) return;
    const FileLock lock(profile / "heavenfall" / ".lock", false);
    if (!lock.held()) return;  // (an installation is running)
    if (!FinishActivation(profile)) return;
    const KeyValues kv = Current(profile);
    if (!kv.count("key") || !fs::is_directory(previous, ec)) return;
    // Interrupted between moving the mods and writing current.ini: the set-aside mod is the recorded one.
    if (!Mismatch(kv, profile, live).empty() && Mismatch(kv, profile, previous).empty()) {
        fs::remove_all(live, ec);
        fs::rename(previous, live, ec);
    }
}

fs::path ProfileOfLibrary(const fs::path& code_lib) {
    const fs::path code = code_lib.lexically_normal().parent_path();
    std::error_code ec;
    if (code.filename() != "code" || !fs::is_regular_file(code.parent_path() / "profile.ini", ec)) return {};
    return code.parent_path();
}

HfLaunch CheckHeavenfall(const fs::path& profile, const fs::path& user) {
    HfLaunch out;
    const KeyValues kv = Current(profile);
    out.reason = Mismatch(kv, profile, ModsDir(user) / kHeavenfallModName);
    out.active = out.reason.empty();
    if (out.active) out.code_lib = BuildDir(kv, profile) / kLib;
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
