#pragma once
#include <deque>
#include <filesystem>
#include <string>
#include <vector>

inline unsigned modelAssetRevision = 0;
namespace AssetChanges {
struct Change {
    unsigned revision;
    std::filesystem::path root;
    std::string path;
};
inline std::deque<Change> recent;
// Main-thread editor mutations can invalidate only the affected paths. Unknown
// legacy revision increments intentionally retain full-cache invalidation.
inline void publish(const std::filesystem::path& root, const std::string& path) {
    recent.push_back(
        {++modelAssetRevision, std::filesystem::absolute(root).lexically_normal(), path});
    while (recent.size() > 256) {
        recent.pop_front();
    }
}
inline bool
since(unsigned revision, const std::filesystem::path& root, std::vector<std::string>& paths) {
    paths.clear();
    if (revision == modelAssetRevision) {
        return true;
    }
    if (root.empty()) {
        return false;
    }
    const auto key = std::filesystem::absolute(root).lexically_normal();
    unsigned expected = revision + 1;
    bool started = false;
    for (const auto& change : recent) {
        if (!started) {
            if (change.revision != expected) {
                continue;
            }
            started = true;
        }
        if (change.revision != expected) {
            return false;
        }
        if (change.root == key) {
            paths.push_back(change.path);
        }
        if (change.revision == modelAssetRevision) {
            return true;
        }
        ++expected;
    }
    return false;
}
inline bool matches(const std::string& path, const std::vector<std::string>& changed) {
    for (const auto& value : changed) {
        if (path == value ||
            (path.size() > value.size() && path.compare(0, value.size(), value) == 0 &&
             (path[value.size()] == '/' || path[value.size()] == '#' ||
              path[value.size()] == '|'))) {
            return true;
        }
    }
    return false;
}
} // namespace AssetChanges
