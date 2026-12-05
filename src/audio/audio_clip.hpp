#pragma once
#include "assets/assets.hpp"
#include "memory/staging_reservation.hpp"
#include <memory>
#include <vector>
inline bool audioAsset(const std::filesystem::path& path) {
    const auto ext = AssetManager::extension(path);
    return ext == ".wav" || ext == ".mp3";
}
std::vector<float> decodeAudioClip(const AssetManager& assets, const std::string& path);
struct DecodedAudioClip {
    LowMemory::StagingReservation staging; // released after samples
    std::vector<float> samples;
};
DecodedAudioClip decodeStagedAudioClip(const AssetManager& assets,
                                       const std::string& path,
                                       std::size_t sameJobHeld = 0);

// Bounded decode window for music/long clips. Owned by a voice, never by the
// device callback; independent cursors permit overlapping playback of one file.
class StreamedAudioClip {
  public:
    StreamedAudioClip(const AssetManager& assets, const std::string& path);
    ~StreamedAudioClip();
    std::size_t frames() const;
    float sample(std::size_t frame, int channel);
    std::size_t memoryBytes() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
bool shouldStreamAudioClip(const AssetManager& assets, const std::string& path);
