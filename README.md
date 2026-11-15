# Lucky Reverb

Dial in the right reverb, fast. Lucky Reverb is a free true-stereo convolution reverb for macOS (VST®3 and AU). It works with Samplicity's free captures of the Bricasti M7 (134 programs, downloaded from Samplicity in one click) and any other impulse-response library, and adds a decay control, a sound map for browsing, and quick ways to blend the reverb in.

Website: https://tomdmaguire.github.io/lucky-reverb/

## Features

- **Sound map**: every program plotted by decay time and brightness, coloured by category. Click a dot to load it, use the arrow keys to move to neighbours (←/→ for shorter or longer, ↑/↓ for brighter or darker), press Tab to switch between the map and the list, and click legend entries to filter by category or favourites. The search box narrows it further. While audio plays, ripples spread from the current program and fade over its decay time.
- **List view** with search across all categories, favourites, and A–Z browsing.
- **Decay**: shortens any program's tail while keeping its frequency-dependent character (highs still die faster than lows).
- **Damping** (250 Hz–20 kHz): above the chosen frequency, highs die away faster, the way a real room soaks up treble: the start of the reverb darkens a little and the tail a lot. Each octave above it halves the decay time.
- **Pre-delay**, plus **Low Cut** (20 Hz–1 kHz, 12 dB/oct) on the reverb only.
- **Width**: narrows the reverb from the IR's natural stereo image down to mono, so it can sit behind its source instead of spreading across the mix. The dry signal is untouched.
- **Output modes**:
  - **Mix**: dry/wet balance that keeps the dry signal near full level until the top of the knob.
  - **Blend**: dry stays at 0 dB and the knob sets the reverb level in dB, like a dry chain plus a 100% wet reverb in an Ableton rack.
  - **Send**: 100% wet, for return tracks.
- **A/B comparison**: two slots each remember the program and every control; click A or B in the top bar to switch.
- **Resizable window** from 75% to 200%: drag the corner or pick a size from the **⋯** menu.
- **True stereo**: separate left- and right-input responses, as captured from the hardware.
- **Your own IRs**: add any number of folders of WAV, AIFF or FLAC impulse responses (**··· → IR folders → Add a folder…**). Each subfolder becomes a category, numbered folder names are tidied, left/right file pairs play in true stereo, and recordings with a hiss floor are measured and trimmed correctly. Works with any WAV, AIFF or FLAC impulse-response library you're licensed to use.
- **Light on CPU**: the long tail is computed on a background thread, so the audio thread uses about 1% of a core per instance with no bursts, even at a 64-sample buffer and with 30-second IRs. Instances also stop processing once the input has been silent for longer than the tail.

## Installing

Download [**Lucky-Reverb.pkg**](https://github.com/tomdmaguire/lucky-reverb/releases/latest/download/Lucky-Reverb.pkg) and open it. It installs the VST3 and Audio Unit (Apple Silicon and Intel) into `/Library/Audio/Plug-Ins`.

Lucky Reverb isn't signed or notarised by Apple (that needs a paid developer account), so macOS won't open the installer the first time. Click **Done**, then go to **System Settings → Privacy & Security**, scroll down and click **Open Anyway**.

A zip for installing by hand is also on the [releases page](https://github.com/tomdmaguire/lucky-reverb/releases/latest); its `INSTALL.txt` explains the steps.

**Updating or removing.** The installer replaces the old version. If you ever copied Lucky Reverb into `~/Library/Audio/Plug-Ins` by hand, delete those copies so your DAW doesn't load the old one. To remove Lucky Reverb, delete `Lucky Reverb.vst3` and `Lucky Reverb.component` from `/Library/Audio/Plug-Ins/VST3` and `/Library/Audio/Plug-Ins/Components`. Your IRs stay in `~/Music/Lucky Reverb`.

## The Bricasti M7 set

The first time you open Lucky Reverb, click **Download Bricasti IRs**. It fetches Samplicity's free captures of the Bricasti M7 (134 programs) straight from Samplicity and sets everything up. To do it by hand instead, download Samplicity's free Bricasti M7 archive, [`Samplicity - Bricasti IRs version 2023-10.zip`](https://cdn.samplicity.com/downloads/Samplicity%20-%20Bricasti%20IRs%20version%202023-10.zip) (964 MB). If that link stops working, it's the **Bricasti M7 impulse response archive** at the very bottom of [Samplicity's downloads page](https://www.samplicity.com/downloads/). Unzip it and move the whole folder into:

```
~/Music/Lucky Reverb/IRs
```

The folder is created the first time the plugin opens. To add more folders, open the **⋯** menu at the top right and choose **IR folders → Add a folder...**. After adding files, choose **IR folders → Rescan all folders** or reopen the plugin window.

The Samplicity IRs are free and offered as-is. They're downloaded from Samplicity rather than bundled, so please don't redistribute them with this plugin or any other product.

Lucky Reverb's only network access is this optional download from cdn.samplicity.com; nothing is sent about you.
## Building

Requirements: macOS 13 or newer, Xcode (with the command line tools selected) and CMake 3.25 or newer, and [Lucky Labs](https://github.com/tomdmaguire/lucky-labs), the suite's shared code, checked out beside this folder (or pass `-DLUCKY_LABS_DIR=<path>`). Ninja is optional but faster. The build is universal (Apple Silicon and Intel).

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

JUCE is fetched automatically by CMake. The build copies the VST3 and AU into your plug-in folders (configure with `-DLUCKY_REVERB_INSTALL_AFTER_BUILD=OFF` to skip that). A standalone app is built alongside them for quick testing.

To release, set the version in `CMakeLists.txt` (`project(... VERSION x.y.z)`), rename the changelog's `## Unreleased` section to `## vx.y.z`, then push a tag `vx.y.z`. GitHub Actions checks the three agree, builds, tests, validates the AU, ad-hoc signs and publishes `Lucky-Reverb.pkg` and a zip, with that changelog section as the release notes. The release workflow can also be run by hand (Actions → Release → Run workflow) to build the packages without publishing.

### Tests and tools

```sh
ctest --test-dir build                                    # unit tests
LUCKY_REVERB_IR_ROOT="$HOME/Music/Lucky Reverb/IRs" \
  build/LuckyReverbTests_artefacts/Release/LuckyReverbTests  # also checks the real Bricasti library
build/LuckyReverbBench_artefacts/Release/LuckyReverbBench <ir.wav> [decay ratio] [block size] [host rate]
build/LuckyReverbBench_artefacts/Release/LuckyReverbBench --paced <ir.wav | synthetic:30> [host rate] [block size]
build/LuckyReverbProbe_artefacts/Release/LuckyReverbProbe <plugin.vst3> <parameter name>
build/LuckyReverbProbe_artefacts/Release/LuckyReverbProbe <plugin.vst3> --timing [block size]
build/LuckyReverbSnapshot <out.png> [list|active|timing|download-failed|search:<text>|mapsearch:<text>|hover:<id>|150%]
build/LuckyReverbSnapshot --check-state                        # A/B and save/restore check
build/LuckyReverbSnapshot --check-keys                         # keyboard navigation check
```

`LuckyReverbBench` measures CPU cost per instance; `--paced` runs at the speed of a real audio device and counts tail samples the background thread missed. `LuckyReverbProbe` measures Lucky Reverb's mix law and per-block CPU (or another plug-in's, if its licence allows).

## Licence

Copyright (C) 2026 Tom Maguire. Lucky Reverb is free software under the [GNU Affero General Public License v3.0](LICENSE), with no warranty. It is built with [JUCE](https://juce.com), used here under the AGPLv3; the licences of the third-party code it includes are in Lucky Labs' [`THIRD-PARTY-NOTICES.txt`](https://github.com/tomdmaguire/lucky-labs/blob/main/Resources/THIRD-PARTY-NOTICES.txt), which ships with every release. The interface is set in Barlow (SIL Open Font License, in [Lucky Labs](https://github.com/tomdmaguire/lucky-labs/blob/main/Resources/Fonts/OFL.txt)).

Lucky Reverb is an independent project and is not affiliated with or endorsed by Bricasti Design or Samplicity. No impulse responses are included with it. Bricasti and M7 are trademarks of Bricasti Design; they're used here only to say which captures Lucky Reverb works with. VST is a registered trademark of Steinberg Media Technologies GmbH. Audio Units is a trademark of Apple Inc. Ableton is a trademark of Ableton AG. Other product names are trademarks of their owners.
