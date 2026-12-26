#include "core/game_source.h"

#include <algorithm>

#include "services/fs/dump_source.h"

namespace linux_port {
namespace fs = std::filesystem;

std::string SourcePathProblem(const fs::path& path) {
    const std::string s = path.string();
    if (s.empty()) return "no path";
    if (s.find('\n') != std::string::npos || s.back() == ' ' || s.back() == '\r') {
        return "a file name with a line break or a trailing space is not supported: rename " + s;
    }
    return {};
}

DumpFile Classify(const fs::path& file) {
    DumpFile out;
    std::error_code ec;
    out.path = fs::absolute(file, ec);
    std::string error = SourcePathProblem(out.path);
    auto opened = error.empty() ? mh4n::fs::PositionedFile::Open(out.path.string(), &error) : nullptr;
    mh4n::fs::dump::Ncch ncch;
    if (!opened || !mh4n::fs::dump::FindNcch(*opened, &ncch, &error)) {
        out.message = error.empty() ? "cannot be read" : error;
        return out;
    }
    out.title_id = ncch.program_id;
    out.title_version = ncch.cia_title_version;
    const auto high = static_cast<std::uint32_t>(ncch.program_id >> 32);
    const auto low = static_cast<std::uint32_t>(ncch.program_id);
    if (!ncch.no_crypto) {
        out.kind = DumpKind::Encrypted;
        out.message = "encrypted: it has to be a decrypted copy of your own";
    } else if ((low == 0x00126300 || low == 0x00126100) && high == 0x00040000) {
        out.kind = DumpKind::Game;
        out.message = "Monster Hunter 4 Ultimate, the game";
    } else if ((low == 0x00126300 || low == 0x00126100) && high == 0x0004000E) {
        out.kind = DumpKind::Update;
        out.message = "Monster Hunter 4 Ultimate, an update";
    } else {
        out.kind = DumpKind::OtherTitle;
        out.message = "not Monster Hunter 4 Ultimate or its update";
    }
    return out;
}

std::string PairProblem(const DumpFile& game, const DumpFile& update) {
    if (game.kind != DumpKind::Game) return "the game file: " + game.message;
    if (update.kind != DumpKind::Update) return "the update file: " + update.message;
    if (static_cast<std::uint32_t>(game.title_id) != static_cast<std::uint32_t>(update.title_id)) {
        return "the game and the update are of different regions";
    }
    return {};
}

GameSource ScanSource(const fs::path& path) {
    GameSource out;
    std::error_code ec;
    const fs::file_status status = fs::status(path, ec);
    if (status.type() == fs::file_type::not_found) {
        out.problem = path.string() + " does not exist";
        return out;
    }
    if (ec) {
        out.problem = "cannot open " + path.string() + ": " + ec.message();
        return out;
    }
    std::vector<fs::path> candidates;
    if (fs::is_regular_file(status)) {
        candidates.push_back(path);
    } else if (fs::is_directory(status)) {
        out.prepared_folder = fs::is_regular_file(path / "exheader.bin", ec) && fs::is_regular_file(path / "code.bin", ec);
        ec.clear();
        for (fs::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
            std::string ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
            std::error_code file_error;
            if ((ext == ".3ds" || ext == ".cci" || ext == ".cxi" || ext == ".cia") && it->is_regular_file(file_error)) {
                candidates.push_back(it->path());
            }
        }
        if (ec) {
            out.problem = "cannot read the folder " + path.string() + ": " + ec.message();
            return out;
        }
    } else {
        out.problem = path.string() + " is neither a file nor a folder";
        return out;
    }
    std::sort(candidates.begin(), candidates.end());
    for (const fs::path& file : candidates) out.files.push_back(Classify(file));

    const DumpFile *game = nullptr, *update = nullptr;
    for (const DumpFile& f : out.files) {
        if (f.kind == DumpKind::Game && !game) game = &f;
    }
    for (const DumpFile& f : out.files) {  // the newest update of the game's region
        if (f.kind == DumpKind::Update && (!game || PairProblem(*game, f).empty()) &&
            (!update || f.title_version > update->title_version)) {
            update = &f;
        }
    }
    if (game) out.game = game->path;
    if (update) out.update = update->path;
    if (!game || !update) {
        const bool encrypted = std::any_of(out.files.begin(), out.files.end(),
                                           [](const DumpFile& f) { return f.kind == DumpKind::Encrypted; });
        out.problem = out.files.empty() ? "no .3ds, .cci, .cxi or .cia file here"
                      : !game           ? "the game (.3ds, .cci or .cxi) was not found"
                                        : "the game's update (.cia) of the same region was not found";
        if (encrypted) out.problem += " (encrypted files cannot be used: decrypted copies of your own are needed)";
    }
    return out;
}

}  // namespace linux_port
