# MAKO REALM — C++17 Mobile RPG

A cross-platform **C++17 + OpenGL ES 3.0 / WebGL 2.0** mobile RPG blending **RuneScape's** tick-based skilling, progression, inventory, and quests with **Final Fantasy VII Remake-inspired** PBR 3D graphics, ATB combat, Materia spells, Stagger breaks, and Limit Breaks.

## Key Features

### FF7 Remake-Inspired PBR 3D Engine (`src/render/`)
- **Cook-Torrance GGX PBR Shading** (GLSL ES 300 es) with metallic/roughness workflows, Fresnel rim lighting, hemisphere twilight sky IBL, and atmospheric height/distance fog.
- **Real-Time Directional Shadow Mapping** (`1024×1024` depth shadow map with 3×3 PCF soft filtering).
- **Multi-Pass Bloom & ACES Filmic Tone Mapping** making the central Mako Reactor Fountain, Mako Crystal veins, Materia spells, and Buster Sword trails glow dramatically.
- **8 Dynamic Colored Point Lights** (Mako Reactor Spire, Forge furnace, flickering Campfire, nearest Mako Crystal vein, Boss core, and live spell impacts).
- **Procedural PBR Textures & 3D Meshes**: Normal-mapped cobblestone, riveted Shinra reactor steel, medieval timber/plaster, glowing Mako crystal facets, articulated SOLDIER hero with sculpted spiky hair and Buster Sword (with glowing Materia sockets), Guard Hounds, Mako Sentinels, and the towering **Ancient Mako Golem** boss.

### RuneScape × FF7 Remake Hybrid Gameplay (`src/game/`)
- **0.6-Second RuneScape Game Tick Loop** paired with 60 FPS smooth movement and animation.
- **8 Levelable Skills** with exponential XP curves: *Attack, Strength, Defense, Magic, Mining, Woodcutting, Fishing,* and *Crafting*.
- **FF7 Remake Combat Fusion**:
  - **2-Segment ATB Gauge** charging over time and faster on melee strikes & gathering.
  - **Materia Spells**: *Fire* (burn DoT), *Blizzard* (chill/slow), *Thunder* (high stagger), *Cure* (Lifestream heal), plus *Braver* Buster cleave.
  - **Stagger Gauge & Elemental Weaknesses**: Exploit enemy weaknesses to fill their Stagger bar and trigger **STAGGERED (200% damage)**!
  - **Limit Break — Cross-Slash**: Charge Limit to 100% and unleash a cinematic multi-slash burst.
- **5 Mako-Fantasy Biomes**: *Aetherbrook Citadel*, *Whispering Mako Woods*, *Luminous River & Pier*, *Midgar Crystal Quarry*, and *Ancient Mako Ruins*.
- **20-Slot Inventory, Forging/Cooking, 3 Multi-Step Quests, & Save/Load Persistence**.

---

## Project Structure

```text
├── CMakeLists.txt              # Unified C++17 build (Desktop, WebAssembly, Android, iOS)
├── src/
│   ├── main.cpp                # Cross-platform SDL2/GLES3 + Emscripten/WebGL2 entry & bridge
│   ├── math/Math.hpp           # Vec2/Vec3/Vec4, Mat4, procedural fbm noise
│   ├── engine/Platform.hpp     # Unified GLES3 / WebGL2 platform header
│   ├── game/
│   │   ├── WorldTerrain.*      # Multi-biome heightmap, river carving, walkability
│   │   └── GameState.*         # 0.6s tick loop, skills, ATB/Stagger/Limit, quests, save/load
│   ├── render/
│   │   ├── Shader.*            # GLSL ES 3.00 compiler & uniform cache
│   │   ├── Texture.*           # Procedural PBR albedo + normal map generator
│   │   ├── Mesh.*              # Sculpted 3D terrain, Buster Sword, spiky hair, crystals, VFX
│   │   └── Renderer.*          # GGX PBR, shadows, bloom, ACES tone mapping, sky, water
│   ├── audio/AudioSynth.*      # Procedural SDL2 PCM SFX synthesizer
│   └── ui/HudRenderer.*        # Native OpenGL ES 3.0 HUD (Android / iOS / Desktop)
├── web/                        # Mobile-playable WebAssembly + FF7 Remake glassmorphic HUD (PWA)
├── android/                    # Android Studio Gradle + NDK CMake + SDL2 GameActivity project
├── ios/                        # iOS Info.plist + Xcode CMake build generator
└── tests/test_gameplay.cpp     # Standalone C++17 gameplay unit tests
```

---

## Building & Running

### 1. Mobile-Playable WebAssembly + WebGL2 Build (Emscripten)
```bash
emcmake cmake -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-web
cp build-web/makorealm.js build-web/makorealm.wasm web/
python3 -m http.server 8088 --directory web
```
Open `http://localhost:8088` on desktop or mobile (or deploy `web/` to any static host — includes `manifest.json` for fullscreen mobile PWA play!).

### 2. Native Desktop (Linux / SDL2 + OpenGL ES 3.0) & C++ Unit Tests
```bash
cmake -B build-native -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-native
ctest --test-dir build-native --output-on-failure
./build-native/makorealm
```

### 3. Android (Android Studio / Gradle + NDK)
1. Clone SDL2 (`release-2.30.x`) into `third_party/SDL2`.
2. Open `android/` in **Android Studio** (SDK 34 + NDK r26+ + CMake 3.22.1).
3. Build & deploy directly to any OpenGL ES 3.0+ Android phone or tablet.

### 4. iOS (Xcode / macOS)
1. Install SDL2 for iOS and set `SDL2_DIR`.
2. Run `./ios/build_ios.sh` to generate `build-ios/MakoRealm.xcodeproj`.
3. Open in Xcode, select your signing team, and deploy to iPhone/iPad.

## Controls
- **Mobile / Touch**: Drag the virtual thumbstick to run, drag the 3D screen to orbit camera, tap terrain/trees/ore/fishing spots/NPCs/enemies to interact, and tap Materia/Braver/Limit buttons on the command deck.
- **Desktop**: `WASD` / Arrow keys to move, Left-click to move/interact/attack, Right-drag to orbit camera, Mouse wheel to zoom, `1` Fire, `2` Blizzard, `3` Thunder, `4` Cure, `5`/`Space` Braver, `Q` Limit Break, `E` Interact Nearest.