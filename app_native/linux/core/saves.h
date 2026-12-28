// Save management, after pc/pc_files.cpp: `root` is the folder that holds sdmc/ (the user folder). A save is checked,
// copied aside first, backed up, then swapped in by renames; a failure leaves the old save in place.
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace linux_port {

struct SaveInfo {
    bool valid = false;
    int hunters = 0;
    std::string title;  // "00126300" (USA) or "00126100" (Europe)
};
SaveInfo DescribeSave(const std::filesystem::path& root);
// Copies the save into <backups>/<time>-<tag>/sdmc/...; the folder made, or empty with *error.
std::filesystem::path BackupSave(const std::filesystem::path& root, const std::filesystem::path& backups,
                                 const std::string& tag, std::string* error);
std::filesystem::path ExportSave(const std::filesystem::path& root, const std::filesystem::path& into,
                                 std::string* error);
// `source`: a folder holding sdmc/ (an export, a backup, an emulator's user folder) or the folder with system and
// user1..3 itself. Backs up the current save first. Also used to restore a backup.
bool ImportSave(const std::filesystem::path& source, const std::filesystem::path& root,
                const std::filesystem::path& backups, std::string* error);
// Puts back what an import cut short had moved aside. Safe to call at any start.
void RecoverSave(const std::filesystem::path& root);
std::vector<std::filesystem::path> ListBackups(const std::filesystem::path& backups);  // newest first

}  // namespace linux_port
