#pragma once
#include "assets/assets.hpp"
#include "audio/audio_clip.hpp"
#include "audio/audio_output.hpp"
#include "core/resource_budget.hpp"
#include "core/streaming_budget.hpp"
#include "core/worker_pool.hpp"
#include "memory/pending_resource.hpp"
#include <map>
#include <memory>

// Deterministic listener selection; disabled/missing-transform listeners cannot hear.
inline Entity activeAudioListener(World& world) {
    Entity selected{};
    world.each<AudioListener, Transform>([&](Entity e, AudioListener& listener, Transform&) {
        if (isActive(world, e) && listener.enabled &&
            (selected == Entity{} || e.index < selected.index)) {
            selected = e;
        }
    });
    return selected;
}
struct AudioGains {
    float left = 0, right = 0;
};
inline AudioGains
spatialAudioGains(const AudioSource& source, const Transform* emitter, const Transform* listener) {
    if (!listener || source.muted) {
        return {};
    }
    const float blend = std::clamp(source.blend, 0.0f, 1.0f);
    const float pan = std::clamp(source.pan, -1.0f, 1.0f);
    const float left2 = std::min(1.0f, 1 - pan), right2 = std::min(1.0f, 1 + pan);
    float attenuation = 0, spatialPan = 0;
    if (emitter) {
        const Vec3 delta = emitter->position - listener->position;
        const float distance = std::sqrt(dot(delta, delta));
        attenuation = source.distance > 0 ? std::clamp(1 - distance / source.distance, 0.0f, 1.0f)
                                          : (distance == 0 ? 1.0f : 0.0f);
        const auto rotation = rotationMatrix(normalize(listener->rotation));
        spatialPan = std::clamp(
            dot(normalize(delta), Vec3{rotation.m[0], rotation.m[1], rotation.m[2]}) + pan,
            -1.0f,
            1.0f);
    }
    return {(1 - blend) * left2 + blend * attenuation * std::min(1.0f, 1 - spatialPan),
            (1 - blend) * right2 + blend * attenuation * std::min(1.0f, 1 + spatialPan)};
}

// Main-thread PCM mixer. No ECS pointers escape into miniaudio's device callback.
class AudioSystem {
    struct Voice {
        Entity entity;
        std::string clip;
        double cursor = 0;
        unsigned restart = 0;
        bool shot = false;
        bool streamChecked = false;
        std::shared_ptr<StreamedAudioClip> stream;
    };
    struct Envelope {
        std::uint64_t key = 0;
        std::vector<float> samples;
        AudioSource result;
        bool finishedFade = false;
    };
    std::array<Envelope, 128> envelopes_;
    std::vector<float> mix_;
    std::vector<Voice> voices;
    std::map<std::string, std::vector<float>> cache;
    AudioOutput output;
    std::filesystem::path root;
    std::size_t cachedBytes = 0;
    std::map<std::string, LowMemory::PendingResource<DecodedAudioClip>> pendingClips_;
    ResourceBudget::Usage trimBudget() {
        for (auto it = cache.begin(); it != cache.end(); ++it) {
            if (std::any_of(voices.begin(), voices.end(), [&](const Voice& v) {
                    return v.clip == it->first;
                })) {
                continue;
            }
            cachedBytes -= it->second.size() * sizeof(float);
            cache.erase(it);
            break;
        }
        return {memoryBytes(), 0};
    }
    ResourceBudget::Client budget_{"audio", [this] { return trimBudget(); }};
    const std::vector<float>& load(const AssetManager& assets, const std::string& path) {
        auto found = cache.find(path);
        if (found != cache.end()) {
            return found->second;
        }
        auto pending = pendingClips_.find(path);
        if (pending == pendingClips_.end()) {
            if (pendingClips_.size() >= 4) {
                throw ResourceBudget::Deferred{};
            }
            auto job = WorkerPool::shared().submit(
                [assets, path] { return decodeStagedAudioClip(assets, path); });
            if (!job) {
                throw ResourceBudget::Deferred{};
            }
            pending = pendingClips_.emplace(path, std::move(*job)).first;
        }
        if (pending->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            throw ResourceBudget::Deferred{};
        }
        try {
            auto& samples = pending->second.get().samples;
            const auto bytes = samples.size() * sizeof(float);
            Streaming::Work streamWork(bytes);
            while (cachedBytes + bytes > 256 * 1024 * 1024) {
                const auto before = cachedBytes;
                budget_.reclaim();
                if (cachedBytes >= before) {
                    throw std::runtime_error("Audio cache active set exceeds 256 MiB budget");
                }
            }
            for (;;) {
                const auto before = memoryBytes();
                budget_.report({before, 0});
                try {
                    budget_.admit({before + samples.capacity() * sizeof(float), 0});
                    break;
                } catch (const ResourceBudget::Deferred&) {
                    throw;
                } catch (const std::runtime_error&) {
                    if (budget_.reclaim().cpu >= before) {
                        throw;
                    }
                }
            }
            auto inserted = cache.emplace(path, std::move(samples));
            cachedBytes += bytes;
            pendingClips_.erase(pending);
            Diagnostics::record("audio.decoded",
                                [&] { return path + " pcm_bytes=" + std::to_string(bytes); });
            budget_.report({memoryBytes(), 0});
            return inserted.first->second;
        } catch (const ResourceBudget::Deferred&) {
            if (pending->second.consumedWithoutResult()) {
                pendingClips_.erase(pending);
            }
            throw;
        } catch (...) {
            pendingClips_.erase(path);
            throw;
        }
    }

  public:
    std::size_t memoryBytes() const {
        std::size_t bytes = voices.capacity() * sizeof(Voice) + mix_.capacity() * sizeof(float) +
                            sizeof(envelopes_);
        for (const auto& envelope : envelopes_) {
            bytes += envelope.samples.capacity() * sizeof(float) +
                     envelope.result.pendingEvents.capacity() * sizeof(int);
        }
        for (const auto& clip : cache) {
            bytes += clip.second.capacity() * sizeof(float);
        }
        for (const auto& voice : voices) {
            if (voice.stream) {
                bytes += voice.stream->memoryBytes();
            }
        }
        return bytes;
    }
    std::size_t cachedClipCount() const {
        return cache.size();
    }
    void publishPreloaded(std::map<std::string, std::vector<float>> clips,
                          const std::filesystem::path& assetRoot) {
        std::size_t incoming = memoryBytes();
        for (const auto& clip : cache) {
            incoming -= clip.second.capacity() * sizeof(float);
        }
        for (const auto& clip : clips) {
            incoming += clip.second.capacity() * sizeof(float);
        }
        budget_.report({memoryBytes(), 0});
        budget_.admit({incoming, 0});
        cache = std::move(clips);
        root = assetRoot;
        cachedBytes = 0;
        for (const auto& clip : cache) {
            cachedBytes += clip.second.size() * sizeof(float);
        }
        budget_.report({memoryBytes(), 0});
    }
    void suspend(bool paused) {
        output.suspend(paused);
    }
    std::string error;
    explicit AudioSystem(bool nullDevice = false) : output(nullDevice) {
        voices.reserve(128);
        mix_.reserve(4800); // normal device block: at most 2400 stereo frames
        for (auto& envelope : envelopes_) {
            envelope.samples.reserve(2400);
            envelope.result.pendingEvents.reserve(64);
        }
    }
    void clear() {
        voices.clear();
        cache.clear();
        pendingClips_.clear();
        cachedBytes = 0;
        output.clear();
        budget_.report({memoryBytes(), 0});
    }
    void start(World& world) {
        clear();
        world.each<AudioSource>([](Entity, AudioSource& a) {
            a.stop();
            if (a.playOnStart) {
                a.play();
            }
        });
    }
    // Deterministic rendering entry point, also used by dummy-device regression tests.
    std::vector<float> render(World& world, const AssetManager& assets, int frames) {
        std::vector<float> result;
        renderInto(world, assets, frames, result);
        return result; // allocation-capable offline/explicit API
    }
    void renderInto(World& world, const AssetManager& assets, int frames, std::vector<float>& mix) {
        frames = std::clamp(frames, 0, 48000);
        voices.erase(
            std::remove_if(voices.begin(),
                           voices.end(),
                           [&](const Voice& voice) {
                               const auto* source = world.tryGet<AudioSource>(voice.entity);
                               return !source ||
                                      (voice.shot ? voice.restart != source->restart
                                                  : source->state == AudioSource::State::Stopped);
                           }),
            voices.end());
        world.each<AudioSource>([&](Entity e, AudioSource& a) {
            if (!std::isfinite(a.pitch)) {
                a.pitch = 1;
            }
            if (!std::isfinite(a.volume)) {
                a.volume = 1;
            }
            if (!std::isfinite(a.pan)) {
                a.pan = 0;
            }
            if (!std::isfinite(a.distance)) {
                a.distance = 0;
            }
            if (!std::isfinite(a.blend)) {
                a.blend = 0;
            }
            a.spatialBlend(a.blend);
            a.setPitch(a.pitch);
            a.setVolume(a.volume);
            a.setPan(a.pan);
            a.setDistance(a.distance);
            bool exists = false;
            for (auto& v : voices) {
                if (v.entity == e && !v.shot) {
                    exists = true;
                    if (v.restart != a.restart || v.clip != a.clip) {
                        v.cursor = 0;
                        v.stream.reset();
                        v.streamChecked = false;
                        v.restart = a.restart;
                        v.clip = a.clip;
                    }
                }
            }
            if (!exists && a.state != AudioSource::State::Stopped && voices.size() < 128) {
                voices.push_back({e, a.clip, 0, a.restart, false});
            }
            for (const auto& shot : a.shots) {
                if (voices.size() < 128) {
                    voices.push_back({e, shot, 0, a.restart, true});
                }
            }
            a.shots.clear();
        });
        std::size_t envelopeCount = 0;
        auto findEnvelope = [&](std::uint64_t key) -> Envelope* {
            for (std::size_t i = 0; i < envelopeCount; ++i) {
                if (envelopes_[i].key == key) {
                    return &envelopes_[i];
                }
            }
            return nullptr;
        };
        for (const auto& voice : voices) {
            const auto key = (std::uint64_t(voice.entity.generation) << 32) | voice.entity.index;
            if (findEnvelope(key)) {
                continue;
            }
            const auto& source = world.get<AudioSource>(voice.entity);
            auto& envelope = envelopes_[envelopeCount++];
            envelope.key = key;
            envelope.samples.clear();
            envelope.finishedFade = false;
            // Fade evaluation needs only scalar state, not clip/shots/strings.
            envelope.result.state = source.state;
            envelope.result.fade = source.fade;
            envelope.result.fadeTarget = source.fadeTarget;
            envelope.result.fadeSeconds = source.fadeSeconds;
            envelope.result.stopAfterFade = source.stopAfterFade;
            envelope.result.pendingEvents.clear();
            envelope.samples.reserve(frames);
            // A source can have only one-shots remaining after its primary clip ends.
            if (envelope.result.state == AudioSource::State::Stopped) {
                envelope.result.state = AudioSource::State::Playing;
            }
            for (int i = 0; i < frames; ++i) {
                envelope.samples.push_back(envelope.result.fade);
                if (isActive(world, voice.entity)) {
                    envelope.result.advanceFade(1.0f / 48000);
                }
                if (envelope.result.state == AudioSource::State::Stopped) {
                    envelope.finishedFade = true;
                    envelope.samples.resize(frames, 0);
                    break;
                }
            }
        }
        const auto listenerEntity = activeAudioListener(world);
        const auto* listener = world.tryGet<Transform>(listenerEntity);
        mix.assign(frames * 2, 0);
        for (auto it = voices.begin(); it != voices.end();) {
            auto* a = world.tryGet<AudioSource>(it->entity);
            if (!a || (it->shot && it->restart != a->restart) ||
                (!it->shot && a->state == AudioSource::State::Stopped)) {
                it = voices.erase(it);
                continue;
            }
            if (!isActive(world, it->entity) || a->state == AudioSource::State::Paused) {
                ++it;
                continue;
            }
            const auto gains = spatialAudioGains(*a, world.tryGet<Transform>(it->entity), listener);
            bool ended = false, failed = false;
            try {
                if (!it->streamChecked) {
                    Streaming::Work streamWork(64 * 1024);
                    if (!cache.count(it->clip) && shouldStreamAudioClip(assets, it->clip)) {
                        budget_.report({memoryBytes(), 0});
                        budget_.admit({memoryBytes() + 64 * 1024, 0});
                        it->stream = std::make_shared<StreamedAudioClip>(assets, it->clip);
                        Diagnostics::record("audio.stream", [&] {
                            return it->clip + " frames=" + std::to_string(it->stream->frames());
                        });
                        budget_.report({memoryBytes(), 0});
                    }
                    it->streamChecked = true;
                }
                const auto* samples = it->stream ? nullptr : &load(assets, it->clip);
                const auto count = it->stream ? it->stream->frames() : samples->size() / 2;
                if (!count) {
                    throw std::runtime_error("Empty audio clip");
                }
                auto sample = [&](std::size_t index, int channel) {
                    return it->stream ? it->stream->sample(index, channel)
                                      : (*samples)[index * 2 + channel];
                };
                const auto* envelope =
                    findEnvelope((std::uint64_t(it->entity.generation) << 32) | it->entity.index);
                if (!envelope) {
                    throw std::runtime_error("Missing bounded audio envelope");
                }
                for (int frame = 0; frame < frames; ++frame) {
                    if (it->cursor >= count) {
                        if (!it->shot && a->looping) {
                            it->cursor = std::fmod(it->cursor, double(count));
                        } else {
                            ended = true;
                            break;
                        }
                    }

                    auto index = static_cast<std::size_t>(it->cursor);
                    auto next = std::min(index + 1, count - 1);
                    float blend = it->cursor - index;
                    float gain = a->volume * envelope->samples[frame];
                    for (int channel = 0; channel < 2; ++channel) {
                        float pan = channel == 0 ? gains.left : gains.right;
                        mix[frame * 2 + channel] +=
                            (sample(index, channel) * (1 - blend) + sample(next, channel) * blend) *
                            gain * pan;
                    }
                    it->cursor += a->pitch;
                }
            } catch (const ResourceBudget::Deferred&) {
                // Silence this block and retry next render; pressure is not Stop/Finish.
            } catch (const std::exception& e) {
                error = e.what();
                failed = true;
                ended = true;
            }
            if (ended) {
                if (!it->shot) {
                    if (failed) {
                        a->stop();
                    } else {
                        a->finish();
                    }
                }
                it = voices.erase(it);
            } else {
                ++it;
            }
        }
        for (auto& value : mix) {
            value = std::clamp(value, -1.0f, 1.0f);
        }
        world.each<AudioSource>([&](Entity e, AudioSource& source) {
            const auto* found = findEnvelope((std::uint64_t(e.generation) << 32) | e.index);
            if (!found) {
                return;
            }
            const auto& result = found->result;
            source.fade = result.fade;
            source.fadeSeconds = result.fadeSeconds;
            if (found->finishedFade) {
                source.stop();
            }
        });
        budget_.report({memoryBytes(), 0});
    }
    void update(World& world, const AssetManager& assets, bool playing) {
        if (!playing) {
            output.clear();
            return;
        }
        if (root != assets.root) {
            clear();
            root = assets.root;
        }
        try {
            output.open();
            const auto queued = output.queuedFrames();
            const int frames = queued < 2400 ? static_cast<int>(2400 - queued) : 0;
            if (!frames) {
                return;
            }
            renderInto(world, assets, frames, mix_);
            output.submit(mix_);
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
};
