#include "audio/AudioSynth.hpp"
#include "engine/Platform.hpp"
#include <algorithm>
#include <cmath>

namespace mr {

AudioSynth::~AudioSynth() {
    shutdown();
}

bool AudioSynth::init() {
    SDL_AudioSpec want{}, have{};
    want.freq = sampleRate_;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = &AudioSynth::audioCallback;
    want.userdata = this;

    dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!dev_) {
        MR_LOG("Audio device unavailable (%s); continuing silently.", SDL_GetError());
        return false;
    }
    sampleRate_ = have.freq;
    SDL_PauseAudioDevice(dev_, 0);
    return true;
}

void AudioSynth::shutdown() {
    if (dev_) {
        SDL_CloseAudioDevice(dev_);
        dev_ = 0;
    }
}

void AudioSynth::addVoice(float fStart, float fEnd, float dur, float vol, int wave, float delay) {
    if (voices_.size() > 32) return;
    Voice v;
    v.freq = fStart;
    v.freqEnd = fEnd;
    v.duration = dur;
    v.volume = vol;
    v.waveType = wave;
    v.delay = delay;
    voices_.push_back(v);
}

void AudioSynth::playCue(SoundCue cue) {
    if (!dev_) return;
    std::lock_guard<std::mutex> lock(mtx_);
    switch (cue) {
        case SoundCue::SwordHit:
            addVoice(520, 140, 0.14f, 0.22f, 1);
            addVoice(900, 320, 0.09f, 0.14f, 2);
            break;
        case SoundCue::FireCast:
            addVoice(220, 90, 0.35f, 0.24f, 2);
            addVoice(360, 180, 0.28f, 0.16f, 1);
            break;
        case SoundCue::IceCast:
            addVoice(1280, 2100, 0.24f, 0.16f, 0);
            addVoice(1680, 920, 0.28f, 0.14f, 3, 0.05f);
            break;
        case SoundCue::ThunderCast:
            addVoice(880, 110, 0.32f, 0.24f, 2);
            addVoice(140, 60, 0.38f, 0.22f, 1, 0.04f);
            break;
        case SoundCue::CureCast:
            addVoice(523.25f, 523.25f, 0.22f, 0.14f, 0, 0.00f);
            addVoice(659.25f, 659.25f, 0.24f, 0.14f, 0, 0.07f);
            addVoice(783.99f, 783.99f, 0.30f, 0.14f, 0, 0.14f);
            addVoice(1046.5f, 1046.5f, 0.38f, 0.12f, 0, 0.21f);
            break;
        case SoundCue::LimitBreak:
            addVoice(220, 880, 0.45f, 0.20f, 1, 0.00f);
            addVoice(440, 660, 0.35f, 0.18f, 1, 0.12f);
            addVoice(660, 120, 0.42f, 0.25f, 2, 0.22f);
            addVoice(880, 880, 0.50f, 0.16f, 0, 0.26f);
            break;
        case SoundCue::MineHit:
            addVoice(1450, 920, 0.12f, 0.16f, 3);
            addVoice(2100, 1600, 0.08f, 0.10f, 0);
            break;
        case SoundCue::ChopHit:
            addVoice(180, 95, 0.12f, 0.20f, 3);
            addVoice(320, 160, 0.07f, 0.12f, 2);
            break;
        case SoundCue::FishSplash:
            addVoice(600, 260, 0.20f, 0.14f, 2);
            addVoice(480, 720, 0.16f, 0.10f, 0, 0.05f);
            break;
        case SoundCue::CraftAnvil:
            addVoice(1320, 1280, 0.26f, 0.18f, 0);
            addVoice(1980, 1920, 0.20f, 0.12f, 3, 0.04f);
            break;
        case SoundCue::StaggerBreak:
            addVoice(980, 240, 0.32f, 0.22f, 1);
            addVoice(1480, 740, 0.25f, 0.18f, 0, 0.06f);
            break;
        case SoundCue::LevelUp:
            // Classic RPG victory arpeggio!
            addVoice(523.25f, 523.25f, 0.18f, 0.16f, 3, 0.00f);
            addVoice(659.25f, 659.25f, 0.18f, 0.16f, 3, 0.10f);
            addVoice(783.99f, 783.99f, 0.18f, 0.16f, 3, 0.20f);
            addVoice(1046.5f, 1046.5f, 0.55f, 0.18f, 0, 0.30f);
            break;
        case SoundCue::EnemyHit:
            addVoice(160, 75, 0.15f, 0.20f, 1);
            break;
        case SoundCue::ItemPickup:
            addVoice(740, 988, 0.14f, 0.12f, 0);
            break;
    }
}

void AudioSynth::flushCues(GameState& state) {
    for (SoundCue c : state.pendingSounds) {
        playCue(c);
    }
    state.pendingSounds.clear();
}

void AudioSynth::audioCallback(void* userdata, Uint8* stream, int len) {
    auto* self = static_cast<AudioSynth*>(userdata);
    int frames = len / static_cast<int>(sizeof(float));
    self->mix(reinterpret_cast<float*>(stream), frames);
}

void AudioSynth::mix(float* out, int frames) {
    std::fill(out, out + frames, 0.0f);
    std::lock_guard<std::mutex> lock(mtx_);
    float dt = 1.0f / float(std::max(8000, sampleRate_));

    for (auto it = voices_.begin(); it != voices_.end(); ) {
        Voice& v = *it;
        for (int i = 0; i < frames; ++i) {
            if (v.delay > 0.0f) {
                v.delay -= dt;
                continue;
            }
            if (v.time >= v.duration) break;
            float k = v.time / std::max(0.001f, v.duration);
            float f = v.freq + (v.freqEnd - v.freq) * k;
            float env = (1.0f - k) * (1.0f - k);
            v.phase += f * dt;
            if (v.phase > 1.0f) v.phase -= std::floor(v.phase);

            float sample = 0.0f;
            if (v.waveType == 0) {
                sample = std::sin(v.phase * TWO_PI);
            } else if (v.waveType == 1) {
                sample = 2.0f * v.phase - 1.0f;
            } else if (v.waveType == 3) {
                sample = 1.0f - 4.0f * std::fabs(v.phase - 0.5f);
            } else {
                noiseState_ = noiseState_ * 1664525u + 1013904223u;
                sample = (float(noiseState_ & 0xFFFFu) / 32768.0f) - 1.0f;
            }
            out[i] += sample * v.volume * env;
            v.time += dt;
        }
        if (v.time >= v.duration) it = voices_.erase(it);
        else ++it;
    }

    for (int i = 0; i < frames; ++i) {
        out[i] = clampf(out[i], -0.85f, 0.85f);
    }
}

} // namespace mr
