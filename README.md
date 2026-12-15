# Phosphor Kick

[![CI](https://github.com/glad2os/phosphor-kick/actions/workflows/ci.yml/badge.svg)](https://github.com/glad2os/phosphor-kick/actions/workflows/ci.yml)

A monophonic kick drum synthesizer for macOS. Play it as a VST3 instrument or render one-shots from the command line. Both use the same Rust engine.

![Phosphor Kick with the Roller preset and waveform display](plugin/Preview.png)

**[VST3 guide in Russian](plugin/README.md)** · **[CLI reference in Russian](docs/CLI.ru.md)** · **[Builds](https://github.com/glad2os/phosphor-kick/actions/workflows/ci.yml)**

## Play a kick

1. Build the plug-in below or download the **Phosphor-Kick-macOS-arm64** artifact from a successful macOS CI run. Extract the artifact and the ZIP inside it.
2. Copy `Phosphor Kick.vst3` into `~/Library/Audio/Plug-Ins/VST3/`. Restart your host. In Ableton Live, enable **Use VST3 Plug-In System Folders** and rescan if needed.
3. Put **glad2os → Phosphor Kick** on a MIDI track. Play any note or click **Trigger**. Start with **Roller**, **Neuro**, **Liquid**, **Schranz**, **Grind** or **Sub 808**.

The plug-in targets Apple Silicon and macOS 13 or later. Builds are ad-hoc signed for development and have no Apple notarization. macOS may block downloaded builds. You can build locally from source.

## Vol. 1 · 24 additional presets

[Browse the bank](presets/Vol1) and open a `.pkick` file with **Load** in version 1.1. In version 1.2, click **Folder** or drop the entire Vol1 folder onto the editor. Click the preset name to browse all subfolders, or use the arrows to step through the bank. Choose **Refresh** after adding files in Finder. The default folder is `~/Music/Phosphor Kick/Presets/`. Each preset uses the internal synth. **End** starts locked for Randomize, so the tail stays in tune as you explore variations.

| Style | Patches | Preview tempo |
|---|---|---:|
| Drum & bass | Razor Wire, Ghost Step, Pressure, Jungle Wood | 174 BPM |
| Techno & Schranz | Forge, Tunnel, Rivet, Furnace | 155 BPM |
| House & garage | Velvet, Jack, Shuffle, Sundown | 126 BPM |
| Hip-hop & trap | Long Wave, Charcoal, Dust Break, Pocket | 90 BPM |
| Trance & hard dance | Orbit, Acid Pulse, Redline, Reverse Arc | 145 BPM |
| Downtempo & experimental | Felt, Water Drop, Hollow Log, Deep Space | 96 BPM |

After building the plug-in, run `target/vst/Inspect --bank target/Vol1` with a fresh output directory to recreate the bank and render 24 WAV one-shots. The [patch definitions](plugin/Bank.h) use the parameter order in [Kick.h](plugin/Kick.h).

## Shape the sound

- Start with a sine oscillator and a synthesized transient. Drop a WAV on **Source** to extract a wavetable or on **Layer** for a separate attack. The project embeds both files, up to 16 MiB each.
- Switch to **Pitch** and drag the four points. **End** sets the final oscillator frequency. Any MIDI note retriggers the same pitch, and velocity sets the level.
- Click a value to type it. Try `55 Hz`, `M33` or `A0` for **End**. The editor uses middle C = C3. Press Enter to apply, Esc to cancel, or Tab to move on.
- Adjust the body EQ, transient, bass cutoff, two-band saturation, asymmetry and rumble. **Sync** follows the host tempo. Choose 1×, 2× or 4× processing.
- Right-click a dial to protect it from **Randomize**. Save sounds as `.pkick` files. **Drag WAV** renders to `~/Music/Phosphor Kick/Renders/`. **Export WAV** lets you choose the destination.

![The pitch editor showing the four points of a kick sweep](plugin/Pitch.png)

## Build the VST3

Install Rust stable (1.87+), Xcode Command Line Tools, CMake 3.22+, Ninja and Git. From the repository root run

```sh
./plugin/build.sh
```

The script fetches JUCE 8.0.6 into `target/vendor/JUCE`, checks its revision, builds the Rust static library, signs the bundle and runs the plug-in and editor tests. It writes `dist/Phosphor Kick.vst3` and leaves your installed copy untouched.

## Render without a DAW

The CLI needs Rust stable only. Run these commands from the repository root. Output paths must be unused.

```sh
cargo build --locked --release
./target/release/kick synth --pitch 0:250,4:142,15:98,42:55 --decay 217ms -o roller.wav
./target/release/kick generate --count 16 --seed 42 -o variations
./target/release/kick bench --count 1000
./target/release/kick --help
```

To use a recording, pass its path after the subcommand, for example `kick synth input.wav -o kick.wav`. Output is mono 32-bit float WAV. With no source the default rate is 48 kHz.

## Timing and presets

Quality 1× adds no filter delay. At 2× and 4× the decimation filters delay the signal by about 6.5 and 9.75 output samples respectively (0.14 and 0.20 ms at 48 kHz). The plug-in reports zero latency to keep existing sessions aligned as before. Use the same quality for layered hits or adjust alignment manually.

The browser scans up to eight subfolder levels, 20,000 directory entries and 2,048 presets. Choose a narrower folder for larger collections. Factory sounds keep your WAVs. Loading a file replaces both slots and displays **WAV REPLACED** if a loaded sample changes. Zoom and Wave/Pitch are local to the plug-in instance.

Format 2 keeps the PK11 header and maps controls by ID. Missing controls use factory defaults. Older snapshots retain the original Cut envelope. WAV resynthesis can sound different because the engine now estimates the fundamental and filters sample-rate conversions.

## Tests

```sh
cargo fmt --all -- --check
cargo clippy --locked --all-targets -- -D warnings
cargo test --locked --all-features
cargo test --locked --release --all-features
```

The macOS job also loads the compiled bundle in a JUCE host at 44.1, 48 and 96 kHz. It checks MIDI timing, stereo output, state recall, editor interactions and WAV export. It compares the version 1.1 state and audio in `tests/fixtures` and checks Vol. 1 settings against `Bank.h`. Editor tests write to `target/`. Use `target/vst/Inspect --screenshots` to update README images.

## Source and credits

The DSP lives in [src](src), the Rust bridge in [src/vst.rs](src/vst.rs) and the JUCE wrapper in [plugin](plugin). The LCD artwork and bitmap glyphs come from [comfyui-phosphor-lcd](https://github.com/glad2os/comfyui-phosphor-lcd). See [the original license](plugin/Phosphor-LICENSE), [JUCE licensing](https://github.com/juce-framework/JUCE/blob/8.0.6/LICENSE.md) and [hound](https://github.com/ruuda/hound). No separate license has been assigned to the original project code.
