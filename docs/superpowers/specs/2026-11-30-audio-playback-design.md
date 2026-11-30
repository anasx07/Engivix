# Audio Playback Design

## Goal

Make `AudioSourceComponent` produce real audio while retaining Engivix bus gain, source gain, fades, music crossfades, loop, pause, and stop behavior. Ensure transient music voices and their scene bookkeeping are released when playback ends or a scene stops/dies.

## Chosen Approach

Use the already-vendored miniaudio v0.11.26 at `ThirdParty/miniaudio` as the cross-platform device and playback backend. Its engine and per-voice `ma_sound` objects map to the existing mixer/source model; its built-in decoders cover WAV, MP3, and FLAC, including the project's current WAV assets. Resolve physical paths through VFS, and load mounted archive entries through the VFS memory-read path.

Keep bus and fade calculations in `AudioMixer`. Synchronize the computed source gain, pitch, pause, and loop state to each backend voice from `Tick()`. Track voices and music entities by a monotonically assigned scene instance ID plus entity handle, rather than storing `Scene*` as long-lived map keys. `Scene` destruction and runtime stop must release backend voices and fade bookkeeping. Music entities created by `PlayMusic()` are transient and are destroyed when stopped or finished.

## Boundaries

- One shared miniaudio engine; no editor audio-device UI or audio capture.
- WAV, MP3, and FLAC playback; additional formats require an explicit decoder dependency.
- Keep serialized `AudioSourceComponent` data unchanged; runtime voice state stays in `AudioMixer`.
- If the output device or a sound fails to initialize, fail that voice cleanly and log the failure; do not crash the scene.
- Recovery/cleanup must release every initialized `ma_sound` before its engine is uninitialized.

## Sources

- Vendored miniaudio v0.11.26 source and official documentation: https://github.com/mackron/miniaudio, https://miniaud.io/docs/manual/
