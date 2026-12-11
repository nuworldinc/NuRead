# NuRead — AAX (Pro Tools native) build notes

NuRead carries its AAX target **from its first build** (Dec 10, 2026),
per Sonny's strengthened AAX-every-build rule — every build of every
plugin ships its tree with VST3 + Standalone + AAX targets together, so
nothing is ever retrofitted later. The pattern mirrors the NuDelay
tree. The AAX target is a **format addition only**: no DSP or editor
source is involved — the same `Source/` builds all three formats.

## What is in the tree

- `CMakeLists.txt`: option `-DNUREAD_BUILD_AAX=ON`. When on, AAX is
  appended to the format list and the build calls
  `juce_set_aax_sdk_path(...)` so JUCE uses the **real** Avid AAX SDK
  instead of the headers-only stub bundled inside JUCE. SDK location
  comes from the `AAX_SDK_PATH` cache variable or environment
  variable; configure fails loudly if AAX is on but no SDK path is
  given. Also set: `AAX_CATEGORY "AAX_ePlugInCategory_None"`.
  **Category choice:** the AAX SDK 2.10.0 category enum
  (`Interfaces/AAX_Enums.h`) has no utility/analyzer bin — its values
  are EQ, Dynamics, PitchShift, Reverb, Delay, Modulation, Harmonic,
  NoiseReduction, Dither, SoundField, HW/SWGenerators, WrappedPlugin,
  Effect, MIDIEffect and None. NuRead is a key/tempo **analyzer** that
  never processes audio, so `AAX_ePlugInCategory_None` is the honest
  fit (it compiles against the real SDK and JUCE accepts it); it is a
  one-line change if Sonny/Marcus prefer a different bin.
- `build-windows-aax.ps1`: Windows build script (VST3 + Standalone +
  AAX).
- `.github/workflows/build-windows-aax.yml` (repo root): manual GitHub
  Actions workflow; fetches the SDK from the private SDK repo at build
  time using this repo's `AAX_SDK_TOKEN` secret. **Note:** the token
  exists today only in the NuVox and NuMic repos — this repo still
  needs it added before that workflow can run.
- `.gitignore` (repo root): hard-blocks any SDK folder from being
  committed.

## The SDK is confidential

The Avid AAX SDK is licensed to Christopher McKinney / NuWorld Inc.
under the Avid developer agreement. **Never commit it to this repo,
never upload it anywhere public.** It lives in the private repo
`nuworldinc/aax-sdk-private` as a release asset and reaches the
Windows runner only through the read-only `AAX_SDK_TOKEN` secret.

## Local verification (Linux)

JUCE builds no `.aaxplugin` on Linux by design; the local proof is
that the AAX configure + target generation succeeds against the real
SDK:

```
cmake -S . -B build-aax -DNUREAD_BUILD_AAX=ON -DAAX_SDK_PATH=<sdk>
# -> configure exits 0, NuRead_AAX target is generated
```

## Build (Windows, VS 2022)

```powershell
.\build-windows-aax.ps1 -AaxSdkPath C:\SDKs\aax-sdk-2-10-0
# -> build-windows\NuRead_artefacts\Release\AAX\NuRead.aaxplugin (UNSIGNED)
```

JUCE compiles the AAX Library from the SDK's own sources
(`Libs/AAXLibrary/source/*.cpp`, `#include`d by JUCE's AAX client), so
no prebuilt AAX `.lib` is needed — the SDK's empty `Libs\Release` /
`Libs\x86_64` placeholder folders are expected and harmless on this
route.

## After the build

- **Unsigned** `.aaxplugin` loads **only in Pro Tools Developer**
  (free; license request via Avid).
- For Sonny's regular Pro Tools the plug-in must be **PACE-signed**
  (Eden tools, free through Avid, issued to NuWorld Inc. as
  publisher). Signing waits on Avid's developer approval + a physical
  iLok 2+ — it is NOT part of this build pass.
