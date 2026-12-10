#pragma once
#include "assets/assets.hpp"
#include "platform/system_trash.hpp"

// Filesystem-only session receipts, deliberately independent of scene undo.
// Keep incomplete receipts after a partial native move/restore failure.
class QtAssetTrash {
    struct Batch {
        std::filesystem::path root;
        std::vector<TrashFile> files;
    };
    std::vector<Batch> batches_;
    static bool inTrash(const TrashFile& file) {
        if (file.trashed.empty()) {
            return false;
        }
        std::error_code error;
        const bool exists = std::filesystem::exists(file.trashed, error);
        return error || exists; // Uncertain accessibility must retain the receipt.
    }

  public:
    bool canRestore(const std::filesystem::path& root) const {
        const auto key = std::filesystem::weakly_canonical(root);
        return std::any_of(batches_.begin(), batches_.end(), [&](const Batch& batch) {
            return batch.root == key && !batch.files.empty();
        });
    }
    void remove(const AssetManager& assets, const std::string& path) {
        if (path.empty() || embeddedAsset(path)) {
            throw std::runtime_error("Choose a standalone asset file");
        }
        if (std::filesystem::is_symlink(assets.root / path)) {
            throw std::runtime_error("Cannot trash an asset symlink");
        }
        const auto file = assets.resolve(path);
        const auto extension = AssetManager::extension(file);
        if (extension == ".legacy" || extension == ".level" || extension == ".import.json" ||
            (path.size() >= 12 && path.compare(path.size() - 12, 12, ".import.json") == 0)) {
            throw std::runtime_error(
                "Level/project documents and import sidecars cannot be trashed independently here");
        }
        if (!std::filesystem::is_regular_file(file) || std::filesystem::is_symlink(file)) {
            throw std::runtime_error("Only regular non-symlink asset files can be trashed here");
        }
        Batch batch{std::filesystem::weakly_canonical(assets.root), {}};
        batch.files.emplace_back(file);
        if (std::filesystem::is_symlink(assets.root / (path + ".import.json"))) {
            throw std::runtime_error("Cannot trash an import-sidecar symlink");
        }
        const auto sidecar = assets.resolve(path + ".import.json");
        if (std::filesystem::exists(sidecar)) {
            if (!std::filesystem::is_regular_file(sidecar) ||
                std::filesystem::is_symlink(sidecar)) {
                throw std::runtime_error("Import sidecar is not a regular non-symlink file");
            }
            batch.files.emplace_back(sidecar);
        }
        // Reserve the persistent recovery entry before any filesystem mutation.
        batches_.push_back(std::move(batch));
        auto& saved = batches_.back();
        try {
            for (auto& receipt : saved.files) {
                receipt.remove();
            }
        } catch (const std::exception& error) {
            const std::string failure = error.what();
            for (auto it = saved.files.rbegin(); it != saved.files.rend(); ++it) {
                try {
                    if (inTrash(*it) && !std::filesystem::exists(it->original)) {
                        it->restore();
                    }
                } catch (...) { /* Keep the receipt for explicit recovery below. */
                }
            }
            saved.files.erase(std::remove_if(saved.files.begin(),
                                             saved.files.end(),
                                             [](const TrashFile& receipt) {
                                                 return receipt.trashed.empty() ||
                                                        !inTrash(receipt);
                                             }),
                              saved.files.end());
            if (saved.files.empty()) {
                batches_.pop_back();
            }
            ++modelAssetRevision;
            throw std::runtime_error(
                "Trash failed: " + failure +
                ". Any incomplete recovery receipts remain available through Restore last trashed asset.");
        }
        ++modelAssetRevision;
    }
    void removeDirectory(const AssetManager& assets, const std::string& path) {
        if (path.empty() || path == "." || embeddedAsset(path)) {
            throw std::runtime_error("Choose a project asset folder");
        }
        const auto directory = assets.resolve(path);
        if (!std::filesystem::is_directory(directory) || std::filesystem::is_symlink(directory)) {
            throw std::runtime_error("Choose an existing non-symlink folder");
        }
        std::size_t entries = 0;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(directory)) {
            ++entries;
            if (entries > 100000) {
                throw std::runtime_error("Folder exceeds the Trash entry limit");
            }
            if (entry.is_symlink()) {
                throw std::runtime_error(
                    "Folder contains a symlink; remove or trash it explicitly first");
            }
            if (!entry.is_regular_file() && !entry.is_directory()) {
                throw std::runtime_error("Folder contains a special file");
            }
            const auto extension = AssetManager::extension(entry.path());
            if (extension == ".level" || extension == ".legacy") {
                throw std::runtime_error(
                    "Folder contains level/project documents; trash those explicitly first");
            }
        }
        Batch batch{std::filesystem::weakly_canonical(assets.root), {}};
        batch.files.emplace_back(directory);
        // Reserve the recovery receipt before the filesystem mutation.
        batches_.push_back(std::move(batch));
        try {
            batches_.back().files.front().remove();
        } catch (...) {
            batches_.pop_back();
            ++modelAssetRevision;
            throw;
        }
        ++modelAssetRevision;
    }
    void restoreLast(const AssetManager& assets) {
        const auto key = std::filesystem::weakly_canonical(assets.root);
        auto found = std::find_if(batches_.rbegin(), batches_.rend(), [&](const Batch& batch) {
            return batch.root == key && !batch.files.empty();
        });
        if (found == batches_.rend()) {
            throw std::runtime_error("No session Trash receipt for this asset root");
        }
        // Preflight every original path before restoring any member. Resolve
        // again to reject a newly inserted parent symlink escaping the root.
        for (const auto& receipt : found->files) {
            const auto relative = receipt.original.lexically_relative(key);
            if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
                throw std::runtime_error("Trash receipt is outside the active asset root");
            }
            const auto target = assets.resolve(relative.generic_string());
            if (std::filesystem::exists(target) || std::filesystem::is_symlink(target)) {
                throw std::runtime_error(
                    "Restore blocked by an existing destination; receipt retained");
            }
            if (!inTrash(receipt)) {
                throw std::runtime_error(
                    "Asset is no longer in Trash (possibly emptied externally); receipt retained");
            }
        }
        try {
            while (!found->files.empty()) {
                found->files.back().restore();
                found->files.pop_back();
            }
        } catch (...) {
            ++modelAssetRevision;
            throw;
        }
        batches_.erase(std::next(found).base());
        ++modelAssetRevision;
    }
};
