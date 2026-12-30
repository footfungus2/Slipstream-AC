![Slipstream for Assetto Corsa — frame generation and upscaling](docs/banner.svg)

<p align="center">
  <a href="https://github.com/footfungus2/Slipstream-AC/releases/latest/download/Slipstream-AC.zip"><strong>Download Slipstream-AC.zip ↓</strong></a>
  &nbsp; · &nbsp; <a href="https://github.com/footfungus2/Slipstream-AC/releases/tag/v1.0.0">v1.0.0 · First release</a>
  &nbsp; · &nbsp; <a href="#install-with-content-manager">Install</a>
  &nbsp; · &nbsp; <a href="#troubleshooting">Troubleshooting</a>
  &nbsp; · &nbsp; <a href="https://github.com/footfungus2/Slipstream-AC/issues">Report an issue</a>
</p>

**Slipstream** adds frame generation, upscaling and supersampling to the original **Assetto Corsa**. Tune the image from the in-game app and compare real and submitted FPS while you drive. Installation uses one Content Manager ZIP. No OptiScaler or separate installer is required.

| Frame generation | Upscaling | Supersampling |
| --- | --- | --- |
| Auto or forced 2×, motion detail and a base FPS limiter | Slipstream Spatial and Temporal, plus CSP FSR 2 and FSR 3.1 | 110%, 125% or 150% with Lanczos downsampling |

## Install with Content Manager

**Before you start** · Use Windows x64, 64-bit Assetto Corsa, Content Manager and Custom Shaders Patch (CSP). The current build targets Direct3D 11 on one SDR screen. It was developed on a Radeon RX 6700 XT with CSP 0.3.1 at 1080p. VR, triples, HDR and exclusive fullscreen are unsupported.

> [!IMPORTANT]
> Close the game and check for an existing `dxgi.dll` in the Assetto Corsa folder. If you used the older Slipstream installer, run its **Restore** option first. For other wrappers, disable the previous mod before installing Slipstream. Keep a copy of your CSP preset.

1. **Download [Slipstream-AC.zip](https://github.com/footfungus2/Slipstream-AC/releases/latest/download/Slipstream-AC.zip).** Choose the named release asset. GitHub’s automatic source archives are for developers.
2. **Drag the unopened ZIP into Content Manager.** Open the install queue at the top right and install **Slipstream**. Check that the mod is enabled in **Mods**. Installing just the Lua app leaves the renderer out.
3. **Check video settings.** Use desktop resolution and non-exclusive fullscreen. For scaling, enable post-processing, FXAA and CSP Graphics Adjustments.
4. **Start a practice session.** Open **Slipstream** in the right-hand app bar. If prompted under **Upscaling**, click **Set up CSP scaling** and then **Confirm CSP scaling**. Saving a scaling mode changes CSP settings across sessions. Restart the session to apply it.

## Pick a starting point

At **1920 × 1080** output, the following settings give you a useful comparison. Start with frame generation off to see how much each mode costs.

| Goal | Upscaling tab | Scene resolution |
| --- | --- | ---: |
| More real FPS when GPU-limited | Spatial → Performance | 1280 × 720 |
| A middle ground | Temporal → Balanced | 1440 × 810 |
| More detail while upscaling | Temporal → Quality | 1600 × 900 |
| Full resolution with CSP temporal filtering | FSR 3.1 → Native | 1920 × 1080 |
| Cleaner edges with GPU headroom | SSAA → 125% | 2400 × 1350 |

**Spatial** uses one frame. **Temporal** uses optical flow to reuse detail from previous frames. **FSR 2 and FSR 3.1** use CSP’s separate implementations and need Extra FX. CSP may download optional components. **SSAA** renders above display resolution and costs more GPU time.

### Frame generation

- **Auto** adds frames when the game can benefit. On a 60 Hz display, it starts around 29–52 real FPS and switches back to real frames near 59 FPS.
- **2×** requests one generated midpoint between eligible real frames. **Off** keeps the original cadence. Press **Ctrl + Shift + G** to toggle forced generation and Off.
- **Real** counts game frames. **Submitted** includes generated frames. A 60 Hz display can still show at most 60 complete refreshes per second. Generated frames do not speed up steering or physics.

> [!TIP]
> For a quick comparison on a 60 Hz monitor, try a replay at a 30 FPS base limit. Toggle Off and 2× while watching the barriers. Return the limit to Off for driving.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| The app says it is waiting for the renderer | Confirm the mod is enabled and the game folder contains `dxgi.dll` and `Slipstream/defaults.ini`. Turn off exclusive fullscreen and HDR. |
| The Upscaling tab still shows 1080p → 1080p | **Now** shows this session. Check the selected preset, save, restart and check for Content Manager presets that override scaling. |
| Driver names smear | Try **HUD protection → Names**. It favors real pixels on bright strokes and can also affect white track markings. |
| Fences shimmer or the road looks grainy | Start with 15–25% sharpness. Compare Temporal Quality with Native or SSAA on the same replay. |
| Steering feels delayed | Disable frame generation, remove the base FPS limit and check real FPS. Avoid stacking frame generators. |
| The ZIP only appears as a Lua app | Use the named release ZIP. See the [manual install](docs/guide.md#manual-install) if your Content Manager build does not detect generic mods. |

## Updates and removal

**Updates → Check for updates** contacts GitHub only when clicked. It checks the latest stable release and opens the release page on request. No images, settings or logs are sent. To update, close the game, disable Slipstream in Mods, drag the new ZIP into Content Manager and re-enable it. Your personal `Slipstream/settings.ini` is kept separately from the bundled defaults.

To uninstall, close the game, **disable Slipstream in Mods**, then remove the package. Restore your previous CSP preset if you changed scaling. The settings file and diagnostic logs remain in the game’s `Slipstream` folder.

Check server rules before multiplayer. Disable the mod where extra graphics DLLs are prohibited. For help, [open an issue](https://github.com/footfungus2/Slipstream-AC/issues) with your GPU, CSP version, mode, resolution and steps to reproduce. Remove personal paths and player names from screenshots or logs.

---

[Quick start](Quick-start.txt) &nbsp; · &nbsp; [How it works](docs/guide.md#render-path) &nbsp; · &nbsp; [Build from source](docs/guide.md#build-on-windows) &nbsp; · &nbsp; [Original test data](tests/RESULTS.md) &nbsp; · &nbsp; [Runtime notices](notices)
