// Manual disk roundtrip/corruption walkthrough. Not an automated test target.
#include "project/json_io.hpp"
#include <iostream>
int main() {
    const auto root = std::filesystem::path(".cache/zstd-asset-walkthrough");
    Json doc = {{"name", "Roundtrip"}, {"vertices", Json::array()}, {"text", "unchanged"}};
    for (int i = 0; i < 10000; ++i) doc["vertices"].push_back({1.25, 2.5, 3.75});
    for (const auto* ext : {".mesh", ".lemesh", ".leanim", ".terrain", ".mat", ".prefab", ".controller"}) {
        auto file = root / (std::string("asset") + ext);
        writeJsonFile(file, doc);
        std::ifstream in(file, std::ios::binary);
        char magic[8]{}; in.read(magic, 8);
        if (std::string(magic,8) != "LEMZ0002" || readJsonFile(file, 1024*1024) != doc) return 1;
        std::cout << ext << " JSON=" << doc.dump().size() << " Zstd=" << std::filesystem::file_size(file) << '\n';
    }
    const auto old = root / "old.mesh";
    { std::ofstream out(old); out << doc.dump(); }
    if (readJsonFile(old,1024*1024) != doc) return 1;
    auto corrupt = root / "asset.mesh";
    { std::fstream out(corrupt, std::ios::binary|std::ios::in|std::ios::out); out.seekp(-1,std::ios::end); char byte=0;out.write(&byte,1); }
    bool rejected = false;
    try { readJsonFile(corrupt, 1024*1024); } catch (const std::exception&) { rejected = true; }
    std::cout << "Legacy plain JSON roundtrip=1 corrupted checksum rejected=" << rejected << '\n';
    return rejected ? 0 : 1;
}
