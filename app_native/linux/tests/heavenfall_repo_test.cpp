// Real network test against upstream: heavenfall_repo_test <empty dir>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "core/heavenfall_repo.h"

using namespace linux_port;
static int failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failed; } } while (0)

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path root = argv[1];
    std::string m;
    CHECK(!LoadHeavenfallSource(root).valid());
    CHECK(SyncHeavenfallSource(root, &m, "file:///nonexistent") == SyncResult::Failed);
    CHECK(SyncHeavenfallSource(root, &m) == SyncResult::Installed);
    const auto s = LoadHeavenfallSource(root);
    CHECK(s.valid());
    std::printf("%s %s\n", s.tag.c_str(), s.commit.c_str());
    CHECK(SyncHeavenfallSource(root, &m) == SyncResult::UpToDate);
    CHECK(SyncHeavenfallSource(root, &m, "file:///nonexistent") == SyncResult::Offline);
    CHECK(LoadHeavenfallSource(root).commit == s.commit);
    std::ofstream(s.path / "LICENSE", std::ios::app) << "x";  // damage
    CHECK(!LoadHeavenfallSource(root).valid());
    CHECK(SyncHeavenfallSource(root, &m) == SyncResult::Installed);
    CHECK(LoadHeavenfallSource(root).valid());
    std::printf("%d failures\n", failed);
    return failed != 0;
}
