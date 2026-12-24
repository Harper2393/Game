#include "engine/Platform.hpp"
#include "game/GameState.hpp"
#include "render/Renderer.hpp"
#include "ui/HudRenderer.hpp"

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/html5.h>
#else
#include "audio/AudioSynth.hpp"
#include <SDL2/SDL.h>
#endif

#include <cmath>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace mr {

struct AppContext {
#if defined(__EMSCRIPTEN__)
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE glCtx = 0;
    double lastTimeMs = 0.0;
    std::vector<int> webSoundQueue;
#else
    SDL_Window* window = nullptr;
    SDL_GLContext glCtx = nullptr;
    AudioSynth audio;
    uint64_t lastCounter = 0;
    bool draggingCam = false;
    bool pointerDown = false;
    float downX = 0.0f, downY = 0.0f;
    float lastX = 0.0f, lastY = 0.0f;
    bool movedWhileDown = false;
#endif

    GameState state;
    Renderer renderer;
    HudRenderer hud;

    int winW = 1280;
    int winH = 720;
    bool running = true;

    std::string cachedJson;
    std::string cachedSave;
    Vec2 extJoy{0.0f, 0.0f};
};

static std::unique_ptr<AppContext> gApp;

#if !defined(__EMSCRIPTEN__)
static void handleDesktopKeyboard(AppContext& app) {
    const Uint8* keys = SDL_GetKeyboardState(nullptr);
    float jx = app.extJoy.x;
    float jy = app.extJoy.y;
    if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT])  jx -= 1.0f;
    if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) jx += 1.0f;
    if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP])    jy -= 1.0f;
    if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN])  jy += 1.0f;
    app.state.setJoystickInput(jx, jy, app.renderer.camera().yaw);
}

static void processEvents(AppContext& app) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT:
                app.running = false;
                break;
            case SDL_WINDOWEVENT:
                if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                    ev.window.event == SDL_WINDOWEVENT_RESIZED) {
                    app.winW = std::max(1, ev.window.data1);
                    app.winH = std::max(1, ev.window.data2);
                    app.renderer.resize(app.winW, app.winH);
                }
                break;
            case SDL_KEYDOWN:
                if (ev.key.repeat) break;
                switch (ev.key.keysym.sym) {
                    case SDLK_1: app.state.castAbility(AbilityId::Fire); break;
                    case SDLK_2: app.state.castAbility(AbilityId::Blizzard); break;
                    case SDLK_3: app.state.castAbility(AbilityId::Thunder); break;
                    case SDLK_4: app.state.castAbility(AbilityId::Cure); break;
                    case SDLK_5:
                    case SDLK_SPACE: app.state.castAbility(AbilityId::Braver); break;
                    case SDLK_q: app.state.useLimitBreak(); break;
                    case SDLK_e: app.state.commandInteractNearest(); break;
                    case SDLK_ESCAPE: app.running = false; break;
                    default: break;
                }
                break;
            case SDL_MOUSEWHEEL:
                app.renderer.zoomCamera(-float(ev.wheel.y) * 1.1f);
                break;
            case SDL_MOUSEBUTTONDOWN:
                app.pointerDown = true;
                app.movedWhileDown = false;
                app.downX = app.lastX = float(ev.button.x);
                app.downY = app.lastY = float(ev.button.y);
                app.draggingCam = (ev.button.button == SDL_BUTTON_RIGHT || ev.button.button == SDL_BUTTON_MIDDLE);
                break;
            case SDL_MOUSEMOTION:
                if (app.pointerDown) {
                    float dx = float(ev.motion.x) - app.lastX;
                    float dy = float(ev.motion.y) - app.lastY;
                    app.lastX = float(ev.motion.x);
                    app.lastY = float(ev.motion.y);
                    float distMoved = std::hypot(app.lastX - app.downX, app.lastY - app.downY);
                    if (distMoved > 8.0f) app.movedWhileDown = true;
                    if (app.draggingCam || app.movedWhileDown) {
                        app.renderer.orbitCamera(-dx * 0.0065f, dy * 0.0055f);
                    }
                }
                break;
            case SDL_MOUSEBUTTONUP:
                if (app.pointerDown && !app.draggingCam && !app.movedWhileDown) {
                    Vec3 hit;
                    if (app.renderer.screenToWorld(float(ev.button.x), float(ev.button.y), hit)) {
                        app.state.commandInteractAt(hit);
                    }
                }
                app.pointerDown = false;
                app.draggingCam = false;
                break;
            default:
                break;
        }
    }
}
#endif

static void tickFrame() {
    if (!gApp || !gApp->running) return;
    auto& app = *gApp;

#if defined(__EMSCRIPTEN__)
    double nowMs = emscripten_get_now();
    float dt = (app.lastTimeMs > 0.0) ? static_cast<float>((nowMs - app.lastTimeMs) * 0.001) : 0.016f;
    app.lastTimeMs = nowMs;
    dt = clampf(dt, 0.001f, 0.08f);

    app.state.setJoystickInput(app.extJoy.x, app.extJoy.y, app.renderer.camera().yaw);
    app.state.update(dt);
    for (SoundCue c : app.state.pendingSounds) {
        if (app.webSoundQueue.size() < 12) app.webSoundQueue.push_back(static_cast<int>(c));
    }
    app.state.pendingSounds.clear();

    app.renderer.updateCamera(app.state, dt);
    app.renderer.render(app.state);
#if !defined(MR_USE_WEB_HUD)
    app.hud.render(app.state, app.winW, app.winH);
#endif
#else
    uint64_t now = SDL_GetPerformanceCounter();
    double freq = static_cast<double>(SDL_GetPerformanceFrequency());
    float dt = (app.lastCounter > 0 && freq > 0.0)
                   ? static_cast<float>((now - app.lastCounter) / freq)
                   : 0.016f;
    app.lastCounter = now;
    dt = clampf(dt, 0.001f, 0.08f);

    processEvents(app);
    handleDesktopKeyboard(app);

    app.state.update(dt);
    app.audio.flushCues(app.state);
    app.renderer.updateCamera(app.state, dt);
    app.renderer.render(app.state);
    app.hud.render(app.state, app.winW, app.winH);
    SDL_GL_SwapWindow(app.window);
#endif
}

} // namespace mr

// ============================================================================
// Extern "C" Bridge for WebAssembly Mobile Touch HUD & Native JNI/ObjC Hooks
// ============================================================================
extern "C" {

void mr_set_joystick(float x, float y) {
    if (!mr::gApp) return;
    mr::gApp->extJoy = {x, y};
}

void mr_tap_screen(float nx, float ny) {
    if (!mr::gApp) return;
    float sx = nx * float(mr::gApp->winW);
    float sy = ny * float(mr::gApp->winH);
    mr::Vec3 hit;
    if (mr::gApp->renderer.screenToWorld(sx, sy, hit)) {
        mr::gApp->state.commandInteractAt(hit);
    }
}

void mr_camera_drag(float dx, float dy) {
    if (!mr::gApp) return;
    mr::gApp->renderer.orbitCamera(-dx * 0.0065f, dy * 0.0052f);
}

void mr_camera_zoom(float delta) {
    if (!mr::gApp) return;
    mr::gApp->renderer.zoomCamera(delta);
}

int mr_cast_ability(int abilityIndex) {
    if (!mr::gApp) return 0;
    if (abilityIndex < 0 || abilityIndex > 5) return 0;
    return mr::gApp->state.castAbility(static_cast<mr::AbilityId>(abilityIndex)) ? 1 : 0;
}

int mr_use_limit_break() {
    if (!mr::gApp) return 0;
    return mr::gApp->state.useLimitBreak() ? 1 : 0;
}

int mr_use_item(int slotIndex) {
    if (!mr::gApp) return 0;
    return mr::gApp->state.useInventorySlot(slotIndex) ? 1 : 0;
}

int mr_craft_item(int recipeId) {
    if (!mr::gApp) return 0;
    return mr::gApp->state.craftRecipe(recipeId) ? 1 : 0;
}

void mr_interact_nearest() {
    if (!mr::gApp) return;
    mr::gApp->state.commandInteractNearest();
}

void mr_accept_quests() {
    if (!mr::gApp) return;
    mr::gApp->state.acceptAllAvailableQuests();
}

void mr_toggle_auto_combat() {
    if (!mr::gApp) return;
    mr::gApp->state.toggleAutoCombat();
}

void mr_set_combat_style(int styleIdx) {
    if (!mr::gApp) return;
    if (styleIdx < 0 || styleIdx > 3) return;
    mr::gApp->state.setCombatStyle(static_cast<mr::CombatStyle>(styleIdx));
}

void mr_preview_character(const char* name, int build, int hairStyle,
                          int hairColor, int skinTone, int outfit, int weaponIdx) {
    if (!mr::gApp) return;
    mr::gApp->state.setCharacterPreview(name ? std::string(name) : "Strife",
                                        build, hairStyle, hairColor, skinTone, outfit, weaponIdx);
}

void mr_create_character(const char* name, int build, int hairStyle,
                         int hairColor, int skinTone, int outfit, int weaponIdx) {
    if (!mr::gApp) return;
    mr::gApp->state.finalizeCharacter(name ? std::string(name) : "Strife",
                                      build, hairStyle, hairColor, skinTone, outfit, weaponIdx);
}

void mr_open_creator() {
    if (!mr::gApp) return;
    mr::gApp->state.inCharacterCreator = true;
    mr::gApp->state.player.weaponDrawn = true;
}

void mr_upload_sprite(int slot, int w, int h, const uint8_t* rgba) {
    if (!mr::gApp || !rgba) return;
    mr::gApp->renderer.uploadSpriteTexture(slot, w, h, rgba);
}

void mr_set_viewport(int w, int h) {
    if (!mr::gApp) return;
    w = std::max(1, w);
    h = std::max(1, h);
    if (w != mr::gApp->winW || h != mr::gApp->winH) {
        mr::gApp->winW = w;
        mr::gApp->winH = h;
#if defined(__EMSCRIPTEN__)
        emscripten_set_canvas_element_size("#canvas", w, h);
#else
        SDL_SetWindowSize(mr::gApp->window, w, h);
#endif
        mr::gApp->renderer.resize(w, h);
    }
}

const char* mr_get_save_string() {
    if (!mr::gApp) return "";
    mr::gApp->cachedSave = mr::gApp->state.serializeSave();
    return mr::gApp->cachedSave.c_str();
}

int mr_load_save_string(const char* data) {
    if (!mr::gApp || !data) return 0;
    return mr::gApp->state.deserializeSave(std::string(data)) ? 1 : 0;
}

const char* mr_get_state_json() {
    if (!mr::gApp) return "{}";
    std::string base = mr::gApp->state.buildStateJson();
    if (!base.empty() && base.back() == '}') base.pop_back();

    std::ostringstream os;
    os << base << ",\"floating\":[";
    const auto& fl = mr::gApp->renderer.projectedFloating();
    float invW = 1.0f / float(std::max(1, mr::gApp->winW));
    float invH = 1.0f / float(std::max(1, mr::gApp->winH));
    for (size_t i = 0; i < fl.size(); ++i) {
        if (i) os << ",";
        const auto& f = fl[i];
        int r = static_cast<int>(mr::clampf(f.color.x * 255.0f, 0, 255));
        int g = static_cast<int>(mr::clampf(f.color.y * 255.0f, 0, 255));
        int b = static_cast<int>(mr::clampf(f.color.z * 255.0f, 0, 255));
        os << "{\"nx\":" << (f.screenPos.x * invW)
           << ",\"ny\":" << (f.screenPos.y * invH)
           << ",\"t\":\"" << f.text
           << "\",\"c\":\"rgb(" << r << "," << g << "," << b << ")\""
           << ",\"a\":" << f.alpha
           << ",\"big\":" << (f.isBig ? "true" : "false") << "}";
    }
    os << "],\"sounds\":[";
#if defined(__EMSCRIPTEN__)
    for (size_t i = 0; i < mr::gApp->webSoundQueue.size(); ++i) {
        if (i) os << ",";
        os << mr::gApp->webSoundQueue[i];
    }
    mr::gApp->webSoundQueue.clear();
#endif
    os << "],\"camYaw\":" << mr::gApp->renderer.camera().yaw << "}";
    mr::gApp->cachedJson = os.str();
    return mr::gApp->cachedJson.c_str();
}

int mr_init(int w, int h) {
#if defined(__EMSCRIPTEN__)
    if (mr::gApp) return 1;
    mr::gApp = std::make_unique<mr::AppContext>();
    auto& app = *mr::gApp;
    app.winW = std::max(1, w);
    app.winH = std::max(1, h);

    emscripten_set_canvas_element_size("#canvas", app.winW, app.winH);
    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.majorVersion = 2;
    attrs.minorVersion = 0;
    attrs.alpha = EM_FALSE;
    attrs.depth = EM_TRUE;
    attrs.stencil = EM_FALSE;
    attrs.antialias = EM_TRUE;
    attrs.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;

    app.glCtx = emscripten_webgl_create_context("#canvas", &attrs);
    if (app.glCtx <= 0) {
        MR_ERR("Failed to create WebGL2 context! handle=%ld", (long)app.glCtx);
        mr::gApp.reset();
        return 0;
    }
    emscripten_webgl_make_context_current(app.glCtx);

    if (!app.renderer.init(app.winW, app.winH)) {
        MR_ERR("Renderer initialization failed.");
        mr::gApp.reset();
        return 0;
    }
    app.lastTimeMs = emscripten_get_now();
    MR_LOG("Mako Realm WebAssembly + WebGL2 initialized (%dx%d)", app.winW, app.winH);
    emscripten_set_main_loop(mr::tickFrame, 0, 0);
    return 1;
#else
    (void)w; (void)h;
    return 1;
#endif
}

} // extern "C"

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

#if defined(__EMSCRIPTEN__)
    return mr_init(1280, 720) ? 0 : 1;
#else
    mr::gApp = std::make_unique<mr::AppContext>();
    auto& app = *mr::gApp;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS) != 0) {
        MR_ERR("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    app.window = SDL_CreateWindow(
        "MAKO REALM — RuneScape x FF7 Remake C++ Engine",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        app.winW, app.winH,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI
    );
    if (!app.window) {
        MR_ERR("SDL_CreateWindow failed: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    app.glCtx = SDL_GL_CreateContext(app.window);
    if (!app.glCtx) {
        MR_ERR("SDL_GL_CreateContext failed: %s", SDL_GetError());
        SDL_DestroyWindow(app.window);
        SDL_Quit();
        return 1;
    }

    SDL_GL_GetDrawableSize(app.window, &app.winW, &app.winH);
    SDL_GL_SetSwapInterval(1);

    if (!app.renderer.init(app.winW, app.winH)) {
        MR_ERR("Renderer initialization failed.");
        return 1;
    }
    app.hud.init();
    app.audio.init();
    app.lastCounter = SDL_GetPerformanceCounter();

    MR_LOG("Mako Realm native GLES3 initialized (%dx%d)", app.winW, app.winH);
    while (app.running) {
        mr::tickFrame();
    }
    app.audio.shutdown();
    app.hud.destroy();
    app.renderer.destroy();
    SDL_GL_DeleteContext(app.glCtx);
    SDL_DestroyWindow(app.window);
    SDL_Quit();
    return 0;
#endif
}
