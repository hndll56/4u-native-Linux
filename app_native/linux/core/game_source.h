// What the player pointed at: a folder (or one file) of dumps, or an already prepared game folder. Reading the files
// is the runtime's parser (fs/dump_source.h); this only looks and classifies.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace linux_port {

enum class DumpKind { Game, Update, Encrypted, OtherTitle, Invalid };

struct DumpFile {
    std::filesystem::path path;  // absolute
    DumpKind kind = DumpKind::Invalid;
    std::uint64_t title_id = 0;
    int title_version = 0;  // a .cia's
    std::string message;
};

struct GameSource {
    std::vector<DumpFile> files;  // every dump-like file seen
    std::filesystem::path game, update;
    bool prepared_folder = false;  // the folder is a game folder already (exheader.bin and code.bin)
    std::string problem;           // why it cannot be prepared; empty: game and update are set
};

// "" or why this path cannot be written into source.txt (the runtime reads one line each, trailing spaces cut).
std::string SourcePathProblem(const std::filesystem::path& path);
GameSource ScanSource(const std::filesystem::path& path);
// Checks a chosen pair (the same rules as PrepareGameFolder's, which checks again).
std::string PairProblem(const DumpFile& game, const DumpFile& update);
DumpFile Classify(const std::filesystem::path& file);

}  // namespace linux_port
