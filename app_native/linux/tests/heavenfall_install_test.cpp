// The installer and launch gate end to end, with stand-ins for Heavenfall's CLI and build_game.py (no game files,
// no network): a local tagged repository and a small real shared library. Argument: an empty directory.
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#include "core/heavenfall_install.h"

using namespace linux_port;
namespace fs = std::filesystem;
static int failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failed; } } while (0)

static void Write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
}
static std::string Read(const fs::path& p) {
    std::ifstream in(p);
    return {std::istreambuf_iterator<char>(in), {}};
}
static void Release(const fs::path& repo, const std::string& tag, const std::string& mode) {
    Write(repo / "core/__main__.py",
          "import os,sys\nout=sys.argv[sys.argv.index('--out')+1]\nos.makedirs(out+'/exefs',exist_ok=True)\n"
          "if '" + mode + "'=='broken': sys.exit('simulated failure')\n"
          "for f in ('exefs/code.bin','exheader.bin','recomp.json'): open(out+'/'+f,'w').write('" + tag + "')\n");
    const std::string git = "git -C '" + repo.string() + "' -c user.name=t -c user.email=t@t ";
    CHECK(std::system((git + "add -A && " + git + "commit -qm " + tag + " && " + git + "tag " + tag).c_str()) == 0);
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const fs::path root = fs::absolute(argv[1]), repo = root / "repo", tools = root / "tools";
    Write(repo / "core/app/cli.py", "\"--port\"\n");
    Write(repo / "requirements.txt", "zstandard\n");
    Write(repo / "LICENSE", "test\n");
    CHECK(std::system(("git init -q '" + repo.string() + "'").c_str()) == 0);
    Write(tools / "build_game.py",
          "import os,subprocess,sys\n"
          "if '--print-id' in sys.argv: print('tools-1'); raise SystemExit\n"
          "out=sys.argv[sys.argv.index('--out')+1]+'/recomp/linux'; os.makedirs(out)\n"
          "subprocess.run(['gcc','-shared','-fPIC','-x','c','-','-o',out+'/mh4u_code_native.so'],"
          "input=b'const unsigned rc_ext_size=4096;',check=True)\n"
          "open(out+'/mh4u_code_native.id','w').write('id')\n");
    Write(tools / "check_game.py",
          "import sys\nif open(sys.argv[sys.argv.index('--dump')+1]).read() == 'wrong': sys.exit('Incompatible game files')\n");
    Write(root / "rom.cia", "rom");
    Write(root / "update.cia", "update");

    HfInstallRequest q;
    q.source_root = root / "source";
    q.profile_dir = root / "profile";
    q.user_dir = root / "user";
    q.tools = tools;
    q.rom = root / "rom.cia";
    q.update = root / "update.cia";
    q.url = "file://" + repo.string();
    HeavenfallInstaller installer;
    auto install = [&](bool update) {
        q.check_upstream = update;
        CHECK(installer.Start(q));
        installer.Wait();
        return installer.Status();
    };
    const fs::path live = q.user_dir / "load/mods/HeavenfallBeta", order = q.user_dir / "load/mods/load_order.txt";

    CHECK(!CheckHeavenfall(q.profile_dir, q.user_dir).active);
    Release(repo, "v0.1.0", "ok");
    HfInstallStatus s = install(false);
    if (s.state != HfState::Done) std::printf("%s\n", s.error.c_str());
    CHECK(s.state == HfState::Done);
    CHECK(Read(live / "exefs/code.bin") == "v0.1.0");
    CHECK(HeavenfallIsManaged(q.user_dir));
    HfLaunch launch = PrepareHeavenfallLaunch(q.config, q.profile_dir, q.user_dir);
    CHECK(launch.active && fs::exists(launch.code_lib));
    const fs::path first = launch.code_lib;

    // nothing changed: nothing rebuilt
    const auto built_at = fs::last_write_time(first);
    CHECK(install(false).state == HfState::Done);
    CHECK(fs::last_write_time(first) == built_at);

    // a failing release keeps the working one
    Release(repo, "v0.2.0", "broken");
    CHECK(install(true).state == HfState::Failed);
    CHECK(Read(live / "exefs/code.bin") == "v0.1.0");
    CHECK(CheckHeavenfall(q.profile_dir, q.user_dir).code_lib == first);

    // a good update replaces mod and library together
    Release(repo, "v0.3.0", "ok");
    CHECK(install(true).state == HfState::Done);
    CHECK(Read(live / "exefs/code.bin") == "v0.3.0");
    CHECK(CheckHeavenfall(q.profile_dir, q.user_dir).code_lib != first);
    CHECK(Read(q.user_dir / "load/mods/_HeavenfallBeta.previous/exefs/code.bin") == "v0.1.0");

    // offline: installed one still verifies and launches
    fs::rename(repo, root / "gone");
    CHECK(install(true).state == HfState::Done);
    CHECK(PrepareHeavenfallLaunch(q.config, q.profile_dir, q.user_dir).active);

    // turned off: the line says so and the game's own library is used
    q.config.enabled = false;
    CHECK(!PrepareHeavenfallLaunch(q.config, q.profile_dir, q.user_dir).active);
    CHECK(Read(order).find("# off: HeavenfallBeta") != std::string::npos);
    q.config.enabled = true;

    // a changed mod file is refused
    Write(live / "exefs/code.bin", "tampered");
    CHECK(!PrepareHeavenfallLaunch(q.config, q.profile_dir, q.user_dir).active);
    CHECK(Read(order).find("# off: HeavenfallBeta") != std::string::npos);
    Write(live / "exefs/code.bin", "v0.3.0");

    // interrupted activation: the recorded mod sits aside, another one is live
    fs::remove_all(q.user_dir / "load/mods/_HeavenfallBeta.previous");
    fs::rename(live, q.user_dir / "load/mods/_HeavenfallBeta.previous");
    RecoverHeavenfall(q.profile_dir, q.user_dir);
    CHECK(CheckHeavenfall(q.profile_dir, q.user_dir).active);

    // incompatible dumps: refused before the mod is made or anything changes
    {
        const std::string before = Read(q.profile_dir / "heavenfall/current.ini");
        Write(q.update, "wrong");
        const HfInstallStatus bad = install(false);
        CHECK(bad.state == HfState::Failed && bad.error.find("Incompatible") != std::string::npos);
        CHECK(Read(q.profile_dir / "heavenfall/current.ini") == before);
        Write(q.update, "update");
    }

    // every code file of every other mod is part of the fingerprint (BPS was missing)
    fs::rename(root / "gone", repo);
    CHECK(install(false).state == HfState::Done);
    CHECK(CheckHeavenfall(q.profile_dir, q.user_dir).active);
    for (const char* f : {"exefs/code.bps", "code.bps", "exefs/code.ips", "code.bin"}) {
        const fs::path patch = q.user_dir / "load/mods/Other" / f;
        const auto lib_before = CheckHeavenfall(q.profile_dir, q.user_dir).code_lib;
        Write(patch, std::string("one ") + f);
        CHECK(!CheckHeavenfall(q.profile_dir, q.user_dir).active);
        CHECK(install(false).state == HfState::Done);
        CHECK(CheckHeavenfall(q.profile_dir, q.user_dir).code_lib != lib_before);
        Write(patch, std::string("two ") + f);
        CHECK(!CheckHeavenfall(q.profile_dir, q.user_dir).active);
        fs::remove_all(q.user_dir / "load/mods/Other");
        CHECK(install(false).state == HfState::Done);
    }
    Write(q.user_dir / "load/mods/Textures/romfs/a", "data only");
    CHECK(CheckHeavenfall(q.profile_dir, q.user_dir).active);  // (no code: nothing to rebuild)

    // the process dies at each step of the activation: the next start has a working Heavenfall
    int release = 4;
    for (const char* at : {"journal", "old-aside", "mod-live", "order", "committed"}) {
        const std::string tag = "v0." + std::to_string(release++) + ".0";
        const std::string old_mod = Read(live / "exefs/code.bin");
        Release(repo, tag, "ok");
        const pid_t child = fork();
        if (child == 0) {
            HeavenfallInstaller dying;
            HfInstallRequest r = q;
            r.check_upstream = true;
            r.checkpoint = [at](const char* s) { if (std::string(s) == at) _exit(9); };
            dying.Start(r);
            dying.Wait();
            _exit(1);
        }
        int status = 0;
        waitpid(child, &status, 0);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 9);
        const HfLaunch after = PrepareHeavenfallLaunch(q.config, q.profile_dir, q.user_dir);
        if (!after.active) std::printf("after %s: %s\n", at, after.reason.c_str());
        CHECK(after.active);
        CHECK(Read(live / "exefs/code.bin") == (std::string(at) == "committed" ? tag : old_mod));
        CHECK(!fs::exists(q.profile_dir / "heavenfall/activation.ini"));
    }

    // writes fail (as on a full disk): the installed one stays
    {
        const std::string old_mod = Read(live / "exefs/code.bin");
        Release(repo, "v0.20.0", "ok");
        CHECK(SyncHeavenfallSource(q.source_root, &s.message, q.url) == SyncResult::Updated);
        const pid_t child = fork();
        if (child == 0) {
            signal(SIGXFSZ, SIG_IGN);
            HeavenfallInstaller full;
            HfInstallRequest r = q;
            r.checkpoint = [](const char* s) {
                if (std::string(s) != "mod-live") return;
                const rlimit none{0, RLIM_INFINITY};
                setrlimit(RLIMIT_FSIZE, &none);
            };
            full.Start(r);
            full.Wait();
            _exit(full.Status().state == HfState::Failed ? 0 : 1);
        }
        int status = 0;
        waitpid(child, &status, 0);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
        CHECK(PrepareHeavenfallLaunch(q.config, q.profile_dir, q.user_dir).active);
        CHECK(Read(live / "exefs/code.bin") == old_mod);
    }

    std::printf("%d failure(s)\n", failed);
    return failed != 0;
}
