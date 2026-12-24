#pragma once

#include "game/GameState.hpp"
#include <SDL2/SDL.h>
#include <mutex>
#include <vector>

namespace mr {

class AudioSynth {
public:
    AudioSynth() = default;
    ~AudioSynth();

    bool init();
    void shutdown();
    void playCue(SoundCue cue);
    void flushCues(GameState& state);

private:
    struct Voice {
        float phase = 0.0f;
        float freq = 440.0f;
        float freqEnd = 440.0f;
        float time = 0.0f;
        float duration = 0.2f;
        float volume = 0.2f;
        int waveType = 0; // 0=sine, 1=saw, 2=noise, 3=triangle
        float delay = 0.0f;
    };

    SDL_AudioDeviceID dev_ = 0;
    int sampleRate_ = 22050;
    std::vector<Voice> voices_;
    std::mutex mtx_;
    uint32_t noiseState_ = 0x12345678u;

    static void audioCallback(void* userdata, Uint8* stream, int len);
    void mix(float* out, int frames);
    void addVoice(float fStart, float fEnd, float dur, float vol, int wave, float delay = 0.0f);
};

} // namespace mr
