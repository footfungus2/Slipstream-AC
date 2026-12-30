# Slipstream technical guide

[Back to the README](../README.md) · [Latest release](https://github.com/footfungus2/Slipstream-AC/releases/latest)

## Manual install

Use this fallback only if Content Manager does not detect the ZIP. Close the game. If a previous installer-managed copy exists, use its Restore function first. Do not proceed if the game directory already contains a different `dxgi.dll`. Only use one installation method at a time.

1. Extract the **release** ZIP to a temporary folder. Open `MODS/Slipstream`.
2. Copy `dxgi.dll`, `apps` and `Slipstream` from there into the folder containing `acs.exe`. Merge folders and leave unrelated files alone. The `.jsgme` file describes the mod to Content Manager.
3. Enable the Lua app in Content Manager. Follow the [video and first-run steps](../README.md#install-with-content-manager).

The release uses a 64-bit unsigned Direct3D 11 DLL. Its system DXGI import points to `C:\Windows\System32\dxgi.dll`. Rebuild locally if Windows is installed elsewhere.

```text
assettocorsa/
├─ acs.exe                         existing game
├─ dxgi.dll                        Slipstream renderer
├─ apps/lua/Slipstream/
│  ├─ Slipstream.lua
│  ├─ manifest.ini
│  ├─ icon.png
│  └─ logo.png
└─ Slipstream/
   ├─ defaults.ini                 shipped
   ├─ Quick-start.txt
   ├─ Runtime notices.txt
   ├─ settings.ini                 created on first use
   └─ session.log                  diagnostics
```

For a **manual update**, close the game and replace only the previously installed files from the same release layout. For a **manual uninstall**, remove only the Slipstream files you copied, first confirming the DLL still belongs to Slipstream. Do not delete the entire `apps` directory. Restore your previous CSP preset to undo scaling changes. Keep the generated settings if you plan to reinstall.

## Configuration

- Slipstream reads `Slipstream/settings.ini` on startup. If the file is missing it copies `defaults.ini` once. A read-only installation can use the defaults but may fail to save changes. Check the game directory permissions if this happens.
- The in-game **Frame generation** tab saves local preferences. The **Upscaling** tab also changes scaling keys in the user's CSP `graphics_adjustments.ini`. Save your CSP preset first. Removing the ZIP alone cannot restore that preset.
- Keep the game at the display's native resolution and choose a render scale from Slipstream. Other video presets may overwrite CSP values when the next session starts. Check **Now** in the Upscaling tab.
- For a clean comparison, use Spatial → Native, sharpness 0% and generation Off. Test the same camera on the same replay after changing one variable at a time.
- The [GitHub Releases API](https://docs.github.com/en/rest/releases/releases#get-the-latest-release) is contacted only by **Check for updates**. The app compares numeric stable tags such as `v1.4.0` and opens only the configured repository's release pages. There is no background updater.

## Build on Windows

Use 64-bit Python 3.12, PowerShell, Windows D3DCompiler 47 and a 64-bit UCRT [LLVM-MinGW toolchain](https://github.com/mstorsjo/llvm-mingw/releases). Put `clang++.exe` and `llvm-dlltool.exe` in the same toolchain directory. From the repository root run

```powershell
.\build.ps1 -Compiler 'C:\dev\llvm-mingw\bin\clang++.exe'
```

The build compiles ten shader entry points, links the renderer, runs GPU checks and validates **build/Slipstream-AC.zip**. The probes exercise a temporary extraction, verifying first-run settings and preservation on a second launch. They require a D3D11 hardware adapter and a display larger than 960 × 540. They leave the game installation untouched.

- Use `-SkipTests` to skip hardware tests while keeping ZIP validation.
- Run `python.exe tools/package_zip.py` to repackage after a documentation or Lua edit. Rebuild after shader or C++ changes.
- To run panel tests, install `lupa==2.9` in a Python virtual environment and run `python.exe tests/panel.py`. The simulated CSP app tests versions, errors and timeouts without contacting GitHub.
- `python.exe tests/session_stats.py` summarizes the [historical 1.0 test data](../tests/RESULTS.md). For procedural GPU test frames, run `build/SlipstreamGPU.exe --dump` in a scratch directory.

## Render path

1. **Application boundary.** The game-local `dxgi.dll` exports the DXGI factories. It wraps the eligible single-screen D3D11 chain only for `acs.exe` or the supplied probe when a local configuration is active. Other processes receive the system factory. The system factory import is bound at build time to the absolute Windows system DXGI path, avoiding an ambiguous module name during CSP startup.
2. **Frame transfer.** The application renders into a same-format logical back buffer. A three-slot [D3D11 shared resource](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ne-d3d11-d3d11_resource_misc_flag) queue and keyed mutexes transfer the finished color image to a second D3D11 device on the same physical adapter. A worker owns all processing and the real flip-model window swap chain. The game context performs the copy and flush. No game image readback is needed.
3. **Scene recovery.** In this CSP version the fullscreen DXGI image can already be desktop-sized even when the 3D scene is smaller. Spatial and Temporal select CSP's Basic Point transfer. The Lua app reports the actual render size and verifies the point setting. The recovery shader gathers an interior copy of each low-resolution sample. Variation among repeated copies provides a mask for overlays drawn later at full resolution. The mask and the panel bounds preserve native HUD pixels where possible. A genuinely smaller swap chain can be reconstructed directly.
4. **Spatial reconstruction.** A separable cubic filter uses four samples per axis. Local diagonal agreement adjusts the interpolation weights. A local range limiter and contrast-dependent luma sharpening reduce overshoot. Native with zero sharpening uses the copy shader. There is no dependency on a vendor upscaler.
5. **Optical flow.** Two real frames feed luma pyramids. A 4 × 4 patch search estimates forward and backward motion at 1/16 resolution. Successive levels compare multiple parent candidates, refine locally and fit subpixel offsets. Standard uses 8-pixel final cells and Fine uses 4-pixel cells. The midpoint shader inverts both endpoint fields, scores the candidate warps with color and motion agreement, and favors a single endpoint at unreliable or occluded pixels. It protects stationary details and panel bounds. The engine supplies neither depth nor velocity buffers.
6. **Temporal reconstruction.** The optional Temporal mode reprojects stabilized history using reverse optical flow. It checks the forward match, clips history to the current neighborhood and reduces history on changing details. Camera cuts reset accumulation. SSAA and CSP FSR use separate CSP paths.
7. **Pacing and controls.** Midpoint and real images are submitted in timestamp order. Timers spread them across the estimated source period. A bounded queue, focus and timing checks, a camera reset from Lua, an image cut detector and pause handling limit invalid interpolation. An image-only cut can result in a repeated endpoint in the midpoint slot. The real-frame limiter advances an absolute deadline and rebases after stalls. The game and app exchange a 176-byte structure through a session-local mapping. Test mappings are isolated by process ID.

Auto uses a filtered base-frame period. It enters generation above 28 FPS and below 88% of the display refresh rate. It leaves above 98% of refresh or below 24 FPS. Between thresholds it retains its state. The manual 2× option still observes safety checks for focus, pauses, timing and camera cuts.
