#include "audio/audio_clip.hpp"
#include <array>
#include <miniaudio.h>

namespace {
std::vector<float> decodeClip(const AssetManager& assets,
                              const std::string& path,
                              LowMemory::StagingReservation* staging,
                              std::size_t sameJobHeld = 0) {
    const auto file = assets.resolve(path);
    if (!audioAsset(file) || std::filesystem::file_size(file) > 32 * 1024 * 1024) {
        throw std::runtime_error("Audio requires WAV or MP3 under 32 MiB");
    }
    auto config = ma_decoder_config_init(ma_format_f32, 2, 48000);
    ma_decoder decoder{};
#ifdef _WIN32
    const auto result = ma_decoder_init_file_w(file.c_str(), &config, &decoder);
#else
    const auto result = ma_decoder_init_file(file.c_str(), &config, &decoder);
#endif
    if (result != MA_SUCCESS) {
        throw std::runtime_error(std::string("Cannot decode audio: ") +
                                 ma_result_description(result));
    }
    struct Close {
        ma_decoder* decoder;
        ~Close() {
            ma_decoder_uninit(decoder);
        }
    } close{&decoder};
    const auto maxSamples = std::vector<float>{}.max_size();
    ma_uint64 length = 0;
    const bool knownLength =
        ma_decoder_get_length_in_pcm_frames(&decoder, &length) == MA_SUCCESS && length;
    if (knownLength && length > maxSamples / 2) {
        throw std::runtime_error("Decoded audio size exceeds representable storage");
    }
    if (knownLength && length > SIZE_MAX / (2 * sizeof(float))) {
        throw std::length_error("Decoded audio byte size overflow");
    }
    if (staging) {
        if (!knownLength) {
            throw std::runtime_error("Staged audio requires a known decoded length; use streaming");
        }
        staging->reserve(std::size_t(length) * 2 * sizeof(float), sameJobHeld);
    }
    std::vector<float> samples;
    if (staging) {
        samples.reserve(std::size_t(length) * 2);
    }
    std::array<float, 4096 * 2> block{};
    for (;;) {
        ma_uint64 frames = 0;
        const auto read = ma_decoder_read_pcm_frames(&decoder, block.data(), 4096, &frames);
        if (read != MA_SUCCESS && read != MA_AT_END) {
            throw std::runtime_error(std::string("Cannot read audio: ") +
                                     ma_result_description(read));
        }
        if (frames > 4096 || frames * 2 > maxSamples - samples.size() ||
            (staging && samples.size() + frames * 2 > std::size_t(length) * 2)) {
            throw std::runtime_error("Decoded audio size exceeds representable storage");
        }
        samples.insert(
            samples.end(), block.begin(), block.begin() + static_cast<std::size_t>(frames) * 2);
        if (read == MA_AT_END || frames == 0) {
            break;
        }
    }
    if (samples.empty()) {
        throw std::runtime_error("Empty audio clip");
    }
    return samples;
}

} // namespace
std::vector<float> decodeAudioClip(const AssetManager& assets, const std::string& path) {
    return decodeClip(assets, path, nullptr); // legacy/offline API, caller owns residency
}
DecodedAudioClip decodeStagedAudioClip(const AssetManager& assets,
                                       const std::string& path,
                                       std::size_t sameJobHeld) {
    DecodedAudioClip result;
    result.samples = decodeClip(assets, path, &result.staging, sameJobHeld);
    return result;
}

struct StreamedAudioClip::Impl {
    ma_decoder decoder{};
    std::array<float, 4096 * 2> window{};
    ma_uint64 length = 0, start = 0, available = 0, position = 0;
    explicit Impl(const AssetManager& assets, const std::string& path) {
        const auto file = assets.resolve(path);
        if (!audioAsset(file) || std::filesystem::file_size(file) > 32 * 1024 * 1024) {
            throw std::runtime_error("Audio requires WAV or MP3 under 32 MiB");
        }
        auto config = ma_decoder_config_init(ma_format_f32, 2, 48000);
#ifdef _WIN32
        const auto result = ma_decoder_init_file_w(file.c_str(), &config, &decoder);
#else
        const auto result = ma_decoder_init_file(file.c_str(), &config, &decoder);
#endif
        if (result != MA_SUCCESS) {
            throw std::runtime_error("Cannot open streamed audio");
        }
        if (ma_decoder_get_length_in_pcm_frames(&decoder, &length) != MA_SUCCESS || !length) {
            ma_decoder_uninit(&decoder);
            throw std::runtime_error("Cannot determine streamed audio duration");
        }
    }
    ~Impl() {
        ma_decoder_uninit(&decoder);
    }
};
StreamedAudioClip::StreamedAudioClip(const AssetManager& assets, const std::string& path)
    : impl_(std::make_unique<Impl>(assets, path)) {}
StreamedAudioClip::~StreamedAudioClip() = default;
std::size_t StreamedAudioClip::frames() const {
    return impl_->length;
}
std::size_t StreamedAudioClip::memoryBytes() const {
    return sizeof(Impl);
}
float StreamedAudioClip::sample(std::size_t frame, int channel) {
    auto& s = *impl_;
    if (frame >= s.length || channel < 0 || channel > 1) {
        return 0;
    }
    if (!s.available || frame < s.start || frame >= s.start + s.available) {
        const auto start = ma_uint64(frame / 4095 * 4095);
        if (s.position != start && ma_decoder_seek_to_pcm_frame(&s.decoder, start) != MA_SUCCESS) {
            throw std::runtime_error("Cannot seek streamed audio");
        }
        s.start = start;
        const auto result =
            ma_decoder_read_pcm_frames(&s.decoder, s.window.data(), 4096, &s.available);
        s.position = start + s.available;
        if ((result != MA_SUCCESS && result != MA_AT_END) || !s.available) {
            throw std::runtime_error("Cannot decode streamed audio");
        }
    }
    return s.window[(frame - s.start) * 2 + channel];
}
bool shouldStreamAudioClip(const AssetManager& assets, const std::string& path) {
    StreamedAudioClip probe(assets, path);
    return probe.frames() > 48000 * 10;
}
