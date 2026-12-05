// Manually invoked real miniaudio PCM staging exercise; no automated target.
#include "audio/audio_clip.hpp"
#include "levels/level_system.hpp"
#include "memory/pending_resource.hpp"
#include <cassert>
#include <fstream>
#include <future>
#include <iostream>
static void little(std::ofstream& out, unsigned value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) {
        out.put(char(value >> (8 * i)));
    }
}
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.current();
    const auto blocks = budget.usage(LowMemory::Tag::Staging).blocks;
    const auto directory = std::filesystem::path(".cache/audio-staging-fixtures");
    std::filesystem::create_directories(directory);
    {
        std::ofstream out(directory / "clip.wav", std::ios::binary);
        out.write("RIFF", 4);
        little(out, 36 + 1024, 4);
        out.write("WAVEfmt ", 8);
        little(out, 16, 4);
        little(out, 1, 2);
        little(out, 1, 2);
        little(out, 48000, 4);
        little(out, 96000, 4);
        little(out, 2, 2);
        little(out, 16, 2);
        out.write("data", 4);
        little(out, 1024, 4);
        for (unsigned i = 0; i < 512; ++i) {
            little(out, (i % 2) ? 4096 : 0, 2);
        }
    }
    AssetManager assets;
    assets.root = directory;
    const auto legacy = decodeAudioClip(assets, "clip.wav");
    {
        LowMemory::PendingResource<DecodedAudioClip> pending(std::async(
            std::launch::async, [assets] { return decodeStagedAudioClip(assets, "clip.wav"); }));
        pending.wait();
        auto& ready = pending.get();
        assert(ready.samples == legacy && ready.staging.bytes() == 512 * 2 * sizeof(float));
        assert(ready.samples.capacity() == ready.samples.size());
        const auto current = budget.current();
        const auto* data = ready.samples.data();
        for (int i = 0; i < 1000; ++i) {
            assert(pending.get().samples.data() == data && budget.current() == current);
        }
    }
    assert(budget.current() == baseline);
    {
        LowMemory::StagingReservation busy;
        busy.reserve(budget.usage(LowMemory::Tag::Staging).limit);
        LowMemory::PendingResource<DecodedAudioClip> denied(std::async(
            std::launch::async, [assets] { return decodeStagedAudioClip(assets, "clip.wav"); }));
        denied.wait();
        try {
            denied.get();
            assert(false);
        } catch (const ResourceBudget::Deferred&) {
        }
        assert(denied.consumedWithoutResult());
    }
    {
        LevelSystem::Transition prepared;
        auto decoded = decodeStagedAudioClip(assets, "clip.wav");
        const auto bytes = decoded.staging.bytes();
        prepared.audioReservations.push_back(std::move(decoded.staging));
        prepared.audio.emplace("clip.wav", std::move(decoded.samples));
        const auto* samples = prepared.audio.at("clip.wav").data();
        auto publication = std::move(prepared);
        assert(publication.audio.at("clip.wav").data() == samples);
        assert(budget.current() == baseline + bytes);
        // Moving the PCM map into its consumer must not release the transition
        // reservation before the consumer admits/publicizes residency.
        auto resident = std::move(publication.audio);
        assert(resident.at("clip.wav") == legacy && budget.current() == baseline + bytes);
        bool impossible = false;
        try {
            decodeStagedAudioClip(assets, "clip.wav", budget.usage(LowMemory::Tag::Staging).limit);
        } catch (const std::length_error&) {
            impossible = true;
        }
        assert(impossible); // own-job aggregate oversize is terminal, not deferred
    }
    assert(budget.current() == baseline);
    assert(budget.usage(LowMemory::Tag::Staging).blocks == blocks);
    std::cout
        << "AUDIO_STAGING_OK real WAV decode equals legacy; known-length PCM reservation; 1000 retained retries; shared-pressure deferral/consumed future; transition move/publication lifetime; cumulative own-job size rejection; clean tracking\n";
}
