// Display-free manual walkthrough; writes only to .cache.
#include "audio/audio_system.hpp"
#include "core/components.hpp"
#include "core/hierarchy.hpp"
#include "rendering/indexed_geometry.hpp"
#include <fstream>
#include <iostream>
int main() {
    const auto box = makeBox({1, 1, 1});
    const auto indexed = indexGeometry(box);
    if (indexed.vertices.size() != 24 || indexed.indices.size() != 36) {
        return 1;
    }
    for (std::size_t i = 0; i < box.vertices.size(); ++i) {
        const auto& a = box.vertices[i];
        const auto& b = indexed.vertices.at(indexed.indices[i]);
        if (a.position.x != b.position.x || a.position.y != b.position.y ||
            a.position.z != b.position.z || a.normal.x != b.normal.x || a.normal.y != b.normal.y ||
            a.normal.z != b.normal.z || a.u != b.u || a.v != b.v) {
            return 1;
        }
    }
    std::filesystem::create_directories(".cache/audio-stream-manual");
    AssetManager assets;
    assets.root = ".cache/audio-stream-manual";
    std::ofstream out(assets.resolve("long.wav"), std::ios::binary);
    auto word = [&](std::uint32_t n, int bytes) {
        for (int i = 0; i < bytes; ++i) {
            out.put(char(n >> (i * 8)));
        }
    };
    const std::uint32_t frames = 48000 * 12;
    out.write("RIFF", 4);
    word(36 + frames * 4, 4);
    out.write("WAVEfmt ", 8);
    word(16, 4);
    word(1, 2);
    word(2, 2);
    word(48000, 4);
    word(192000, 4);
    word(4, 2);
    word(16, 2);
    out.write("data", 4);
    word(frames * 4, 4);
    for (std::uint32_t i = 0; i < frames; ++i) {
        word(std::uint16_t(i % 20000), 2);
        word(std::uint16_t(-(int(i) % 20000)), 2);
    }
    out.close();
    if (!shouldStreamAudioClip(assets, "long.wav")) {
        return 1;
    }
    const auto pcm = decodeAudioClip(assets, "long.wav");
    StreamedAudioClip stream(assets, "long.wav");
    if (stream.frames() != frames) {
        return 1;
    }
    for (auto frame : {0u, 4094u, 4095u, 4096u, 8190u, 100000u, frames - 1, 0u, 4095u}) {
        for (int channel = 0; channel < 2; ++channel) {
            if (std::abs(stream.sample(frame, channel) - pcm[frame * 2 + channel]) > .00001f) {
                return 1;
            }
        }
    }
    World world;
    const auto listener = world.create();
    world.add(listener, Transform{});
    world.add(listener, AudioListener{});
    const auto emitter = world.create();
    world.add(emitter, Transform{});
    AudioSource source;
    source.clip = "long.wav";
    source.pitch = .5f;
    source.looping = true;
    source.play();
    world.add(emitter, source);
    AudioSystem mixer(true);
    auto mixed = mixer.render(world, assets, 12000);
    if (!mixer.error.empty() || mixer.cachedClipCount() != 0) {
        return 1;
    }
    for (int frame = 0; frame < 12000; ++frame) {
        const double cursor = frame * .5;
        const auto index = std::size_t(cursor);
        for (int channel = 0; channel < 2; ++channel) {
            const auto expected = pcm[index * 2 + channel] * (1 - (cursor - index)) +
                                  pcm[(index + 1) * 2 + channel] * (cursor - index);
            if (std::abs(mixed[frame * 2 + channel] - expected) > .00001) {
                return 1;
            }
        }
    }
    world.get<AudioSource>(emitter).pause();
    const auto paused = mixer.render(world, assets, 100);
    for (const auto value : paused) {
        if (value != 0) {
            return 1;
        }
    }
    world.get<AudioSource>(emitter).resume();
    mixed = mixer.render(world, assets, 1);
    if (std::abs(mixed[0] - pcm[6000 * 2]) > .00001) {
        return 1;
    }
    world.get<AudioSource>(emitter).stop();
    mixed = mixer.render(world, assets, 1);
    if (mixed[0] != 0 || !mixer.error.empty()) {
        return 1;
    }
    std::cout << "MIXER_OK pitch=.5; pause/resume/stop; no full PCM cache\n";
    std::cout << "INDEX_OK expanded=36 unique=24 ordered_indices=36; STREAM_OK frames=" << frames
              << " pcm_bytes=" << pcm.size() * sizeof(float)
              << " window_bytes=" << stream.memoryBytes() << '\n';
}
