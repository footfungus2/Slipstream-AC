# RX 6700 XT verification · pre-release testing

These measurements and hashes come from a development build with a standalone installer. The public release uses a Content Manager ZIP. See the [release notes](https://github.com/footfungus2/Slipstream-AC/releases/latest) for the current ZIP checksum.

The tests ran on a Radeon RX 6700 XT with one 1920 × 1080, 60 Hz SDR display, Windows 11 x64 and CSP 0.3.1. The packaged executable and game-local DLL are identified at the end of this report.

## Offline Assetto Corsa

The final build used the stock benchmark replay, Quality upscaling, Auto generation, Standard motion and 30% sharpening. The ordinary CSP Lua app started without a forced-open window. It reported a 1600 × 900 scene and Basic Point mode. The display chain was 1920 × 1080. The test temporarily changed only Slipstream's base limit during the replay, first to 30 and then back to unlimited.

| Window in quality-auto.csv | Base limit | Real frames | Midpoint slots | Real FPS | Submitted FPS | Dropped captures |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 13.71–22.14 s | Off | 842 | 0 | 99.88 | 99.88 | 0 |
| 22.56–34.76 s | 30 | 366 | 366 | 30.00 | 60.00 | 0 |
| 35.18–44.44 s | Off | 941 | 0 | 101.62 | 101.62 | 0 |

The rate calculation subtracts cumulative counts at the first and last samples of each continuous state and divides by elapsed wall time. Transition samples are separated. The final window includes shutdown. The cap was a controlled low-frame-rate demonstration. These windows show Auto switching and a doubling of presentation submissions at the cap. They are different parts of the replay and cannot establish a rendering performance gain over stock Assetto Corsa.

These counters record successful calls to the display swap chain. The [DXGI Present contract](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-present) permits queued frames to be discarded. Scanout and end-to-end steering latency were not measured. The display operates at 60 Hz. An image cut can duplicate the latest real image in a midpoint slot, and an explicit camera reset skips the slot. The shader tests below check actual generated pixels separately.

The game exited normally. Before installing the final saved profile, the test restored and verified 135 baseline files by hash. The saved profile leaves the limiter off. No online session was launched. The offline tests started the 64-bit simulator with CSP directly. The Content Manager launch button itself was not exercised.

### Additional integration checks

- An earlier Quality replay used forced 2× without a base cap. From 36.13 to 53.85 s, the renderer submitted 1,753 real frames and 1,753 midpoints. That is 98.93 real and 197.86 submitted FPS with zero dropped captures.
- An earlier offline practice session at Magione with the Lotus Elise exercised the CSP app in the cockpit, Balanced 1440 × 810 input, Fine motion, Auto and keyboard switching. The first limiter produced about 57 real FPS at a 60 target. The final implementation advances absolute deadlines to remove accumulated timer drift. The final DXGI checks below verify 30 and 60.
- The earlier Quality and Balanced traces predate the final limiter and enlarged HUD mask. The shortcut in the delivered build goes from Auto to forced 2× on the first press. The earlier practice check went from Auto to Off. The final Auto benchmark used the app command interface.

The three recordings under `results` contain only relative-time and numeric telemetry. Run `python.exe .\tests\session_stats.py` from the source root to summarize them. The phase key combines state, acknowledged command number, scene width and scene height. State 0 is Off, 2 is active generation, 3 is Auto passing real frames, 4 is background and 5 is paused. The displayed rates in the raw records update less often than the cumulative counts. No track, replay, vehicle, account, game image or user configuration is included.

## Image validation on the GPU

`gpu.cpp` draws procedural reference data through the actual D3D11 shaders and reads the results into staging textures. The score is mean absolute RGB channel error in 8-bit levels, with lower values better. Translation tests omit a 72-pixel border where the scene can enter or leave the frame. Mixed motion omits a 10-pixel border.

| Synthetic motion | Hold latest | Standard midpoint |
| --- | ---: | ---: |
| +8, 0 px | 22.741 | 0.725 |
| +24, 0 px | 36.430 | 0.714 |
| −18, +10 px | 39.658 | 1.249 |
| +42, −16 px | 44.532 | 0.947 |
| +64, 0 px | 42.755 | 0.269 |
| Yaw, zoom and independently moving foreground | 28.626 | 5.289 |

The mixed-motion reference is rendered independently at the halfway time. A simple average of its two endpoint images scored 25.395. Fine motion scored 4.783. The unsharpened native copy, static pair, fixed HUD interior and black-to-white cut each scored 0.000. These are controlled scenes, and game results depend on visibility, repeated textures, reflections and motion.

At 640 × 360 to 960 × 540 the synthetic upscaling pattern scored 3.916 with nearest sampling and 2.693 with reconstruction. Combined Fine motion and upscaling scored 2.878 against the known high-resolution midpoint. All three 1080p scale presets reconstructed synthetic Basic Point inputs identically to the direct-input path on this GPU.

| Native overlay at 1080p | HUD protection off | HUD protection on | Explicit panel bounds |
| --- | ---: | ---: | ---: |
| Quality | 13.060 | 2.601 | 0.000 |
| Balanced | 15.391 | 2.872 | 0.000 |
| Performance | 16.185 | 1.844 | 0.000 |

The overlay test uses an artificial readout with single-pixel strokes, slanted lines and changing colors. It measures the error only inside the overlay. It does not predict a percentage improvement for every in-game HUD.

## Presentation and recovery

- Both the classic and modern DXGI probes finished with 258 real frames and 193 midpoint slots. Each native DXGI counter reached 451, matching the renderer. No captures were dropped. The probes covered resize, regular and test presents, pause, resume, camera cuts and Auto activation and deactivation. Sustained limiter measurements were within 0.1 FPS of 30 and 60 on the reference build.
- The LuaJIT test exercised the 176-byte shared layout, the waiting view and eight renderer states, queued controls, saving, the 30 FPS choice, camera cuts and pause.
- Installer tests used a temporary fake game tree. They checked foreign DLL refusal, preservation of unrelated files, Unicode and comments, updating every preset, exact restoration, later user changes, modified package files, duplicate INI sections and keys, rollback and retry.
- The delivered manager recognized the final installation and selected Quality and Auto. Restore records matched the pre-install hashes of video.ini, graphics_adjustments.ini and dxgi_tweaks.ini. The saved race, audio, existing upscaler and CSP binaries were unchanged.

## Historical build hashes

SHA-256 values for the tested build follow. A local rebuild of the C# package can have different assembly metadata.

```text
50a15d3e53469379fbb3aab2a050151b570899b58d27f31076b1e2569948bcf8  Slipstream.exe
62731c2797a0067823db92ea3701a04511165bba1b8b0725daa6d446af7daf0c  dxgi.dll
81cc2b52668bdb4aed7037282eff71e1b003fc8435119195c91ae66ca89c350a  Slipstream.lua
220b1f6dcf7ed9de66f6e3d137911f55641e51d6965d99e01c6cfc81957dec37  Quick-start.txt
```
