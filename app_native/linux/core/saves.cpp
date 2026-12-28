#include "core/saves.h"

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <stdexcept>

namespace linux_port {
namespace fs = std::filesystem;
namespace {

constexpr const char* kTitles[] = {"00126300", "00126100"};
constexpr const char* kZeros = "00000000000000000000000000000000";
constexpr std::uintmax_t kSystemSize = 512, kUserMin = 81408, kUserMax = 512 * 1024;
constexpr char kMetadata[16] = {0, 0, 4, 0, 0, 0, 0, 0, 4, 0, 0, 0, 1, 0, 0, 0};

fs::path Sdmc(const fs::path& root) { return root / "sdmc" / "Nintendo 3DS" / kZeros / kZeros; }
fs::path TitleDir(const fs::path& root, const std::string& t) { return Sdmc(root) / "title" / "00040000" / t / "data"; }
fs::path DataDir(const fs::path& root, const std::string& t) { return TitleDir(root, t) / "00000001"; }
fs::path MetaFile(const fs::path& root, const std::string& t) { return TitleDir(root, t) / "00000001.metadata"; }
fs::path ExtDir(const fs::path& root, const std::string& t) {
    return Sdmc(root) / "extdata" / "00000000" / (t == "00126100" ? "00001261" : "00001263");
}

// Regular files and folders only: a symbolic link could reach outside the chosen folder.
void CopyTree(const fs::path& from, const fs::path& to) {
    const auto status = fs::symlink_status(from);
    if (fs::is_symlink(status)) throw std::runtime_error(from.string() + " is a symbolic link");
    if (fs::is_directory(status)) {
        fs::create_directories(to);
        for (const auto& entry : fs::directory_iterator(from)) CopyTree(entry.path(), to / entry.path().filename());
    } else if (fs::is_regular_file(status)) {
        fs::create_directories(to.parent_path());
        fs::copy_file(from, to, fs::copy_options::overwrite_existing);
        if (fs::file_size(from) != fs::file_size(to)) throw std::runtime_error("short copy of " + from.string());
    } else {
        throw std::runtime_error(from.string() + " is not a regular file");
    }
}

void CheckData(const fs::path& data, bool need_system) {
    const fs::path system = data / "system";
    if (fs::is_regular_file(system)) {
        if (fs::file_size(system) != kSystemSize) throw std::runtime_error("the system file is not 512 bytes");
    } else if (need_system) {
        throw std::runtime_error("there is no system file");
    }
    for (int u = 1; u <= 3; ++u) {
        const fs::path f = data / ("user" + std::to_string(u));
        if (!fs::exists(f)) continue;
        const auto size = fs::file_size(f);
        if (size != 0 && (size < kUserMin || size > kUserMax)) {
            throw std::runtime_error(f.filename().string() + " has a size no MH4U save has");
        }
    }
}

std::string Stamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d_%H-%M-%S", &tm);
    return text;
}

fs::path Fresh(const fs::path& parent, const std::string& name) {
    fs::path out = parent / name;
    for (int n = 2; fs::exists(out); ++n) out = parent / (name + "-" + std::to_string(n));
    return out;
}

void CopySaveParts(const fs::path& from, const fs::path& to, const std::string& t) {
    CopyTree(DataDir(from, t), DataDir(to, t));
    if (fs::exists(MetaFile(from, t))) CopyTree(MetaFile(from, t), MetaFile(to, t));
    if (fs::exists(ExtDir(from, t))) CopyTree(ExtDir(from, t), ExtDir(to, t));
}

fs::path CopySaveTo(const fs::path& root, const fs::path& out) {
    const SaveInfo info = DescribeSave(root);
    if (!info.valid) throw std::runtime_error("there is no save yet");
    CopySaveParts(root, out, info.title);
    return out;
}

}  // namespace

SaveInfo DescribeSave(const fs::path& root) {
    SaveInfo info;
    std::error_code ec;
    for (const char* t : kTitles) {
        if (fs::file_size(DataDir(root, t) / "system", ec) != kSystemSize || ec) continue;
        info.valid = true;
        info.title = t;
        for (int u = 1; u <= 3; ++u) {
            const auto size = fs::file_size(DataDir(root, t) / ("user" + std::to_string(u)), ec);
            if (!ec && size > 0) ++info.hunters;
        }
        break;
    }
    return info;
}

fs::path BackupSave(const fs::path& root, const fs::path& backups, const std::string& tag, std::string* error) {
    const fs::path out = Fresh(backups, Stamp() + "-" + tag);
    try {
        return CopySaveTo(root, out);
    } catch (const std::exception& e) {
        std::error_code ec;
        fs::remove_all(out, ec);
        if (error) *error = e.what();
        return {};
    }
}

fs::path ExportSave(const fs::path& root, const fs::path& into, std::string* error) {
    const fs::path out = Fresh(into, "MH4U save " + Stamp());
    try {
        if (!fs::is_directory(into)) throw std::runtime_error("the chosen folder does not exist");
        return CopySaveTo(root, out);
    } catch (const std::exception& e) {
        std::error_code ec;
        fs::remove_all(out, ec);
        if (error) *error = e.what();
        return {};
    }
}

void RecoverSave(const fs::path& root) {
    std::error_code ec;
    const fs::path old = root / ".mh4u-old";
    if (fs::exists(root / ".mh4u-swapping", ec)) {
        for (const char* t : kTitles) {
            // moved aside = the new one may be half in: the old one comes back
            for (const auto& [kept, place] : {std::pair{old / t / "data", DataDir(root, t)},
                                              std::pair{old / t / "extdata", ExtDir(root, t)}}) {
                if (!fs::exists(kept, ec)) continue;
                fs::remove_all(place, ec);
                fs::create_directories(place.parent_path(), ec);
                fs::rename(kept, place, ec);
                if (ec) return;  // keep the journal and the old copy for the next start
            }
        }
    }
    fs::remove(root / ".mh4u-swapping", ec);
    fs::remove_all(old, ec);
    fs::remove_all(root / ".mh4u-incoming", ec);
}

bool ImportSave(const fs::path& source, const fs::path& root, const fs::path& backups, std::string* error) {
    RecoverSave(root);
    const fs::path incoming = root / ".mh4u-incoming", old = root / ".mh4u-old";
    try {
        const SaveInfo current = DescribeSave(root);
        const SaveInfo found = DescribeSave(source);
        std::string title = found.title;
        if (found.valid) {
            if (current.valid && current.title != title) {
                throw std::runtime_error("that save is from another region of the game");
            }
            CheckData(DataDir(source, title), true);
            CopySaveParts(source, incoming, title);
        } else {
            const bool has_user = fs::is_regular_file(source / "user1") || fs::is_regular_file(source / "user2") ||
                                  fs::is_regular_file(source / "user3");
            if (!has_user && !fs::is_regular_file(source / "system")) {
                throw std::runtime_error("no MH4U save in that folder");
            }
            if (!current.valid) {
                throw std::runtime_error("choose the folder that holds sdmc: the save's region cannot be told from these files");
            }
            title = current.title;
            CheckData(source, false);
            for (const char* name : {"system", "user1", "user2", "user3"}) {
                const fs::path from = fs::is_regular_file(source / name) ? source / name
                                      : std::string(name) == "system"  ? DataDir(root, title) / name
                                                                       : fs::path();
                if (!from.empty()) CopyTree(from, DataDir(incoming, title) / name);
            }
        }
        if (!fs::exists(MetaFile(incoming, title))) {
            std::ofstream(MetaFile(incoming, title), std::ios::binary).write(kMetadata, sizeof kMetadata);
        }
        if (current.valid) {
            std::string why;
            if (BackupSave(root, backups, "before-import", &why).empty()) {
                throw std::runtime_error("the current save could not be backed up: " + why);
            }
        }
        std::ofstream(root / ".mh4u-swapping") << title << '\n';
        auto swap = [&](const fs::path& staged, const fs::path& place, const fs::path& aside) {
            if (!fs::exists(staged)) return;
            fs::create_directories(place.parent_path());
            if (fs::exists(place)) {
                fs::create_directories(aside.parent_path());
                fs::rename(place, aside);
            }
            fs::rename(staged, place);
        };
        swap(DataDir(incoming, title), DataDir(root, title), old / title / "data");
        swap(ExtDir(incoming, title), ExtDir(root, title), old / title / "extdata");
        fs::rename(MetaFile(incoming, title), MetaFile(root, title));
        fs::remove(root / ".mh4u-swapping");
        std::error_code ec;
        fs::remove_all(old, ec);
        fs::remove_all(incoming, ec);
        return true;
    } catch (const std::exception& e) {
        RecoverSave(root);
        if (error) *error = e.what();
        return false;
    }
}

std::vector<fs::path> ListBackups(const fs::path& backups) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(backups, ec)) {
        if (entry.is_directory(ec)) out.push_back(entry.path());
    }
    std::sort(out.rbegin(), out.rend());
    return out;
}

}  // namespace linux_port
