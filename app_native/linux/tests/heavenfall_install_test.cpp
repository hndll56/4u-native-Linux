// The installer and launch gate end to end, with stand-ins for Heavenfall's CLI and build_game.py (no game files,
// no network): a local tagged repository and a small real shared library. Argument: an empty directory.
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

    std::printf("%d failure(s)\n", failed);
    return failed != 0;
}
