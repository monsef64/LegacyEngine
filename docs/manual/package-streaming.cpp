// Manual authenticated-export walkthrough. No automated target/registration.
// Include implementation solely to exercise private chunk envelope helpers.
#include "../../src/project/game_export.cpp"
#include "memory/package.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
#include <thread>
int main() {
    using namespace GameExport;
    const auto root = std::filesystem::path(".cache/package-streaming-manual");
    std::filesystem::create_directories(root);
    Footer footer{};
    randomBytes(footer.key, 32);
    randomBytes(footer.id, 16);
    std::memcpy(footer.magic, "LEGACYPLAYER0001", 16);
    const auto executable = root / "demo";
    const auto data = root / "demo_Data";
    std::filesystem::create_directories(data);
    {
        std::ofstream out(executable, std::ios::binary);
        out.write(reinterpret_cast<const char*>(&footer), sizeof footer);
    }
    std::vector<unsigned char> source(1024 * 1024 + 117);
    for (std::size_t i = 0; i < source.size(); ++i) {
        source[i] = static_cast<unsigned char>((i * 17 + i / 79) % 251);
    }
    for (const auto* codec : {"lz4", "zstd", ""}) {
        for (unsigned i = 0; i < 2; ++i) {
            const auto first = i * 1024 * 1024;
            const auto end = std::min(source.size(), std::size_t(first) + 1024 * 1024);
            std::vector<unsigned char> part(source.begin() + first, source.begin() + end);
            const auto file = data / chunkName(i);
            const auto label = "chunk/" + std::to_string(i);
            if (std::string(codec) == "lz4") {
                seal(file, part, footer, label);
            } else { // Legacy zstd/raw envelope, same authenticated chunk label.
                auto payload = std::string(codec) == "zstd"
                                   ? compressAssetZstd(part.data(), part.size())
                                   : DocumentBytes(part.begin(), part.end());
                std::vector<unsigned char> encrypted(40 + payload.size());
                randomBytes(encrypted.data(), 24);
                const auto ad = label + "/" + hex(footer.id, 16);
                crypto_aead_lock(encrypted.data() + 40,
                                 encrypted.data() + 24,
                                 footer.key,
                                 encrypted.data(),
                                 reinterpret_cast<const unsigned char*>(ad.data()),
                                 ad.size(),
                                 payload.data(),
                                 payload.size());
                std::ofstream out(file, std::ios::binary);
                out.write(reinterpret_cast<const char*>(encrypted.data()), encrypted.size());
            }
            assert(open(file, footer, label, codec) == part);
        }
        Json manifest = {
            {"format", *codec ? "LegacyGame2" : "LegacyGame1"},
            {"compression", codec},
            {"chunkBytes", 1024 * 1024},
            {"chunks", 2},
            {"total", source.size()},
            {"files",
             Json::array({{{"path", "Assets/a.bin"}, {"size", 100}},
                          {{"path", "Assets/b.bin"}, {"size", source.size() - 100}}})}};
        const auto text = manifest.dump();
        seal(data / "manifest.bin", {text.begin(), text.end()}, footer, "manifest");
        std::filesystem::path mountedRoot;
        std::shared_ptr<const RuntimeFiles> workerOwner;
        {
            Mounted mounted;
            mount(executable, mounted);
            mountedRoot = mounted.root;
            assert(!std::filesystem::exists(mounted.root / "Assets/a.bin"));
            assert(!std::filesystem::exists(mounted.root / "Assets/b.bin"));
            AssetManager assets;
            assets.root = mounted.root / "Assets";
            // Root-only legacy subsystems discover the same weakly registered VFS.
            assert(!assets.runtimeFiles);
            const auto listing = assets.files();
            assert(listing.size() == 2 && listing[0] == "a.bin" && listing[1] == "b.bin");
            assert(!std::filesystem::exists(mounted.root / "Assets/a.bin"));
            const auto a = readBytes(assets.resolve("a.bin"), source.size());
            assert(!std::filesystem::exists(mounted.root / "Assets/b.bin"));
            const auto b = readBytes(assets.resolve("b.bin"), source.size());
            assert(a == std::vector<unsigned char>(source.begin(), source.begin() + 100));
            assert(b == std::vector<unsigned char>(source.begin() + 100, source.end()));
            {
                Mounted concurrent;
                mount(executable, concurrent);
                AssetManager reader;
                reader.root = concurrent.root / "Assets";
                assert(!std::filesystem::exists(reader.root / "a.bin"));
                assert(!std::filesystem::exists(reader.root / "b.bin"));
                std::thread first([reader] {
                    assert(std::filesystem::file_size(reader.resolve("a.bin")) == 100);
                });
                std::thread second([reader, &source] {
                    assert(std::filesystem::file_size(reader.resolve("b.bin")) ==
                           source.size() - 100);
                });
                first.join();
                second.join();
            }
            workerOwner = mounted.files;
            bool remountRejected = false;
            try {
                mount(executable, mounted);
            } catch (...) {
                remountRejected = true;
            }
            assert(remountRejected);
        }
        assert(std::filesystem::exists(mountedRoot));
        workerOwner->materialize("a.bin");
        workerOwner.reset();
        assert(!std::filesystem::exists(mountedRoot));
    }
    // Authentication rejects tampering before decompression/publication.
    {
        const auto file = data / chunkName(0);
        seal(file, source, footer, "chunk/0");
        std::fstream out(file, std::ios::binary | std::ios::in | std::ios::out);
        out.seekg(24);
        char x = 0;
        out.read(&x, 1);
        x ^= 1;
        out.seekp(24);
        out.write(&x, 1);
        out.close();
        bool rejected = false;
        try {
            (void)open(file, footer, "chunk/0", "lz4");
        } catch (...) {
            rejected = true;
        }
        assert(rejected);
        // Last loop wrote a raw manifest; rewrite matching lazy LZ4 metadata.
        Json manifest{
            {"format", "LegacyGame2"},
            {"compression", "lz4"},
            {"chunkBytes", 2 * 1024 * 1024},
            {"chunks", 1},
            {"total", source.size()},
            {"files", Json::array({{{"path", "Assets/bad.bin"}, {"size", source.size()}}})}};
        const auto text = manifest.dump();
        seal(data / "manifest.bin", {text.begin(), text.end()}, footer, "manifest");
        Mounted mounted;
        mount(executable, mounted); // asset corruption is checked on demand
        rejected = false;
        try {
            mounted.files->materialize("bad.bin");
        } catch (...) {
            rejected = true;
        }
        assert(rejected && !std::filesystem::exists(mounted.root / "Assets/bad.bin"));
        assert(!std::filesystem::exists(mounted.root / ".legacy-runtime/partial"));
    }
    LowMemory::MappedFile mapping;
    assert(mapping.open(executable) && mapping.size() == sizeof footer);
    assert(!mapping.open(executable, 1) && mapping.size() == 0 && !mapping.data());
    assert(!mapping.open(root) && !mapping.data());
    {
        std::ofstream empty(root / "empty");
    }
    assert(!mapping.open(root / "empty"));
#ifndef _WIN32
    std::error_code ec;
    std::filesystem::remove(root / "link", ec);
    std::filesystem::create_symlink("demo", root / "link");
    assert(!mapping.open(root / "link"));
#endif
    std::cout
        << "PACKAGE_STREAMING_OK encrypted LZ4/zstd/raw demand mount; lazy native VFS; cross-chunk files; cleanup; authentication rejection; bounded mappings; symlink/directory/empty rejection\n";
}
