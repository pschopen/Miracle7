# Miracle7

**An algorithmic reverb that tries to get close to the sound of a legendary hardware unit.**

Miracle7 is an attempt to develop a reverb algorithm that sounds similar to the one Bricasti uses in the M7: dense, smooth halls and rooms, natural early reflections and a tail that never sounds metallic. It is an independent
implementation written from scratch. It does not use convolution or sampled impulse responses. Everything you hear is computed live by the algorithm.

![Format](https://img.shields.io/badge/format-AU%20%7C%20VST3%20%7C%20Standalone-4fb0ff)
![License](https://img.shields.io/badge/license-GPL--3.0-4fb0ff)

![Miracle7 with the factory preset Large Hall](docs/large-hall.png)

## Features

- **Two algorithms**
  - **Classic**: a static, focused, solid tail.
  - **Fluid**: the fine structure moves from note to note, wide and alive.
- **Early reflections from a reflection pattern**: set where the reflections peak (Position), how fast they build
  up (Lead) and how long they take to fade (Spread), plus their level and high cut.
- **Late reverb** with level, high cut, Diffusion, Density and Motion.
- **Shape page**: reverb time over frequency, with draggable low and high multipliers and crossovers.
- **Bass Bloom**: a swelling low frequency layer under the early reverb.
- **Echo**: a distant echo with level, time and motion.
- **5 band EQ on the reverb signal**: low shelf, three bells, high shelf, drawn as a curve with draggable points.
- **217 factory presets** in banks: Halls, Rooms, Chambers, Plates, Spaces and Ambience, for both
  algorithms.
- **Workflow**:
  - user presets
  - A/B compare
  - undo / redo
  - tooltips on every control
  - double-click a control to return to the preset's value
  - click a value to type a new one (units are optional: `12k`, `800 ms`, `1,5 kHz`)
- Resizable graphite user interface with a dot matrix display.

## Building

Requirements: CMake 3.22 or newer and a C++17 compiler. JUCE 8 (8.0.15) is included as a git submodule in
`libs/JUCE`, so clone with submodules:

```bash
git clone --recurse-submodules https://github.com/pschopen/Miracle7.git
```

In an existing clone, run `git submodule update --init` instead. Then build:

```bash
cmake -B build -DMIRACLE7_BUILD_PLUGIN=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The plugins end up in `build/src/plugin/Miracle7_artefacts/Release/`. To copy them to the user plugin folders
automatically, add `-DMIRACLE7_COPY_AFTER_BUILD=ON` to the first command.

Options:

| Option | Default | |
|---|---|---|
| `MIRACLE7_BUILD_VST3` | `ON` | build the VST3 |
| `MIRACLE7_BUILD_STANDALONE` | `ON` | build the standalone app |
| `MIRACLE7_COPY_AFTER_BUILD` | `OFF` | install the plugins after building |

Developed and tested on macOS, where the AU and VST3 are built. Other platforms supported by JUCE should work but
have not been tested.

## Project layout

```
src/dsp/      the reverb engine (early field, late field, equaliser), no JUCE dependency
src/plugin/   plugin, parameters, presets and user interface (JUCE)
libs/JUCE/    JUCE 8 (git submodule)
```

## Disclaimer

Bricasti and M7 are trademarks of Bricasti Design. Miracle7 is an independent project. It is not affiliated with,
endorsed by or connected to Bricasti Design. The product names are used only to describe the sound this project
aims for.

## License

The Miracle7 source code (everything outside `libs/`) is free software under the
[GNU General Public License v3.0 or later](LICENSE).

The plugin is built with JUCE, which this project uses under the AGPLv3 (JUCE is available under the AGPLv3 or a
commercial licence; see [libs/JUCE/LICENSE.md](libs/JUCE/LICENSE.md)). Section 13 of the GPLv3 permits combining
GPLv3 code with AGPLv3 code. The JUCE parts stay under the AGPLv3, so the compiled plugin binaries (AU, VST3,
Standalone) as a whole are also subject to the AGPLv3 terms.

Copyright (C) 2026
