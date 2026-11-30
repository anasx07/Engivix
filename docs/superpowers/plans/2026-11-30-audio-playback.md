# Audio Playback Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Add working cross-platform audio playback to Engivix and stop leaking transient music entities or scene fade/voice state.

**Architecture:** Build the existing vendored miniaudio v0.11.26 under `ThirdParty/miniaudio`. `AudioMixer` owns one miniaudio engine and active `ma_sound` instances, maps them to ECS audio sources by stable scene instance ID and entity handle, and syncs source controls from `AudioSourceComponent`. Scene lifetime hooks release all backend voices and fade state; transient music entities are removed on stop or completion.

**Tech Stack:** C++20, CMake FetchContent, miniaudio 0.11.22, EnTT, existing VFS and `AudioSourceComponent`.

**Spec:** `docs/superpowers/specs/2026-11-30-audio-playback-design.md`

## Global Constraints

- Preserve existing `AudioMixer` and Lua/Blueprint audio APIs.
- Do not change serialized `AudioSourceComponent` fields or scene file compatibility.
- Support WAV, MP3, and FLAC through built-in miniaudio decoding.
- Resolve project/engine paths through VFS before playback.
- No new tests or test runs in this change; verify changed-file whitespace and inspect API call sites.

## Review Focus

- Missing or unsupported audio file/device: fail the voice cleanly and keep the scene running.
- Pause/resume: resume at the same playback position; pause must not silently consume the rest of the file.
- Fade and crossfade completion: release backend voice and destroy only transient music entities.
- Scene stop/destruction: release every backend voice and remove all scene-keyed fade state.
- Repeated play/stop of one entity: never initialize duplicate backend voices or uninitialize a sound twice.

---

### Task 1: Add the pinned audio backend

**Files:**
- Modify: `CMakeLists.txt`
- Modify: `src/Runtime/Engine/CMakeLists.txt`

**Interfaces:**
- Produces the `miniaudio` CMake target and makes `miniaudio.h` available to Engine.

- [ ] Add the vendored miniaudio directory, keep examples/tests/tools disabled, and link the `miniaudio` target privately to `Engine`.
- [ ] Confirm the implementation uses miniaudio's own `miniaudio.c` target once, with no second `MINIAUDIO_IMPLEMENTATION` definition.

### Task 2: Add stable scene identity and lifetime cleanup

**Files:**
- Modify: `src/Runtime/Engine/include/Engivix/Scene/Scene.h`
- Modify: `src/Runtime/Engine/src/Scene/Scene.cpp`
- Modify: `src/Runtime/Engine/include/Engivix/Audio/AudioMixer.h`
- Modify: `src/Runtime/Engine/src/Audio/AudioMixer.cpp`

**Interfaces:**
- `Scene::GetInstanceId() const -> uint64_t` returns a unique ID assigned at construction.
- `AudioMixer` fade, active voice, and music-entity maps use scene instance ID plus entity handle.
- `AudioMixer::ClearSceneFades(Scene*)` stops/releases scene voices and clears scene-owned maps.

- [ ] Add monotonically assigned scene instance IDs and call audio cleanup from both runtime-stop and scene-destructor paths.
- [ ] Replace `m_SceneFades` raw `Scene*` keys with scene IDs; add voice storage and music entity tracking using the same scene ID.
- [ ] Ensure cleanup tolerates repeated calls and removes stale entity entries.

### Task 3: Implement audio playback and synchronize mixer state

**Files:**
- Modify: `src/Runtime/Engine/include/Engivix/Audio/AudioMixer.h`
- Modify: `src/Runtime/Engine/src/Audio/AudioMixer.cpp`

**Interfaces:**
- `AudioMixer` owns one miniaudio engine through a private backend state object.
- `Tick(Scene*, float)` synchronizes playing ECS sources to miniaudio voices and cleans completed voices.

- [ ] Initialize/uninitialize the engine with RAII and handle device initialization failure without throwing into scene updates.
- [ ] Resolve sound paths through VFS, initialize exactly one `ma_sound` per playing scene/entity, and apply bus-combined gain, pitch, loop, pause/resume position, and stop state.
- [ ] Tear down `ma_sound` before erasing voice state; stop playback if its ECS entity or source component disappears.
- [ ] Log initialization/decode errors without failing scene updates.

### Task 4: Close music lifecycle leaks

**Files:**
- Modify: `src/Runtime/Engine/src/Audio/AudioMixer.cpp`

**Interfaces:**
- `PlayMusic()` marks its entity as a transient music voice in the mixer-owned scene/entity set.
- `CrossfadeMusic()` and `StopMusic()` retain their current signatures and fade behavior.

- [ ] Destroy transient music entities after immediate stop, completed fade-out, or natural end of non-looping playback.
- [ ] Keep authored `AudioSourceComponent` entities intact when their sounds stop.
- [ ] Ensure `ClearSceneFades()` releases music entities/voices safely on runtime stop and scene destruction.

### Verification

- [ ] Run `git diff --check` on the touched files.
- [ ] Do not add or run tests/build commands unless requested; report this limitation clearly.
