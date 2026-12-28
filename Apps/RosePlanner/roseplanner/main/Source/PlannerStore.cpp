#include "PlannerStore.h"

#include <app/paths.h>
#include <tactility/log.h>

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

namespace {

constexpr auto* TAG = "RosePlanner";
// A generous bound for a personal planner database; protects the app heap from
// a damaged or unrelated file.
constexpr size_t MAX_DB_SIZE = 512 * 1024;

bool ensureDirectory(const char* directory) {
    const size_t length = std::strlen(directory);
    if (length == 0 || length >= 256) return false;
    char buffer[256] {};
    std::memcpy(buffer, directory, length + 1);
    for (char* p = buffer + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            mkdir(buffer, 0755);
            *p = '/';
        }
    }
    mkdir(buffer, 0755);
    struct stat info {};
    return stat(buffer, &info) == 0 && S_ISDIR(info.st_mode);
}

bool readWholeFile(const std::string& path, std::string& content) {
    FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) return false;
    content.clear();
    char buffer[512];
    size_t length = 0;
    while (content.size() <= MAX_DB_SIZE && (length = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        content.append(buffer, length);
    }
    const bool ok = std::ferror(file) == 0 && content.size() <= MAX_DB_SIZE;
    std::fclose(file);
    return ok;
}

bool writeWholeFileAtomically(const std::string& path, const std::string& temporary, const std::string& content) {
    FILE* file = std::fopen(temporary.c_str(), "wb");
    if (file == nullptr) return false;
    bool ok = std::fwrite(content.data(), 1, content.size(), file) == content.size();
    ok = std::fflush(file) == 0 && ok;
    ok = std::fclose(file) == 0 && ok;
    if (!ok) {
        unlink(temporary.c_str());
        return false;
    }
    // FAT can't rename onto an existing file; the old database is only removed
    // once the replacement has been written completely.
    unlink(path.c_str());
    if (rename(temporary.c_str(), path.c_str()) != 0) {
        unlink(temporary.c_str());
        return false;
    }
    return true;
}

} // namespace

bool PlannerStore::init(const char* appId) {
    if (appId == nullptr) return false;
    char directory[256] {};
    if (app_paths_get_user_data_directory(appId, directory, sizeof(directory)) != ERROR_NONE) {
        LOG_E(TAG, "Can't resolve the user data directory");
        return false;
    }
    if (!ensureDirectory(directory)) {
        LOG_E(TAG, "Can't create the user data directory");
        return false;
    }
    root = directory;
    while (!root.empty() && root.back() == '/') root.pop_back();
    return !root.empty();
}

bool PlannerStore::openAt(const std::string& rootDirectory) {
    if (rootDirectory.empty() || !ensureDirectory(rootDirectory.c_str())) return false;
    root = rootDirectory;
    while (!root.empty() && root.back() == '/') root.pop_back();
    return !root.empty();
}

bool PlannerStore::preserveUnreadable() const {
    if (root.empty()) return false;
    const std::string backup = getPreservedPath();
    unlink(backup.c_str());
    if (rename(getPath().c_str(), backup.c_str()) != 0) {
        LOG_E(TAG, "Can't move the unreadable database aside");
        return false;
    }
    return true;
}

PlannerLoadResult PlannerStore::load(PlannerDb& db) const {
    if (root.empty()) return PlannerLoadResult::Error;
    struct stat info {};
    if (stat(getPath().c_str(), &info) != 0) return PlannerLoadResult::Missing;

    std::string content;
    if (!readWholeFile(getPath(), content)) {
        preserveUnreadable();
        return PlannerLoadResult::Corrupt;
    }
    if (!parsePlannerDb(content, db)) {
        preserveUnreadable();
        return PlannerLoadResult::Corrupt;
    }
    return PlannerLoadResult::Ok;
}

bool PlannerStore::save(const PlannerDb& db) const {
    if (root.empty()) return false;
    const std::string content = serializePlannerDb(db);
    if (!writeWholeFileAtomically(getPath(), getTemporaryPath(), content)) {
        LOG_E(TAG, "Can't write %s", getPath().c_str());
        return false;
    }
    return true;
}
