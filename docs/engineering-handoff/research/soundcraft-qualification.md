# SoundCraft qualification, licensing and provenance

The [Phase 01 baseline](soundcraft-phase-01.md#pinned-reference-baseline) identifies the two upstream revisions. “Passed” here refers to the stated configuration and fixture. It does not imply use of physical hardware or production readiness.

## Acquisition and reproduction

The checkout was acquired with `git clone --depth 1 --single-branch --branch main https://github.com/storytold/soundcraft.git "$research/soundcraft"` on 2026-12-06. Initial sandbox DNS failed. The approved network acquisition succeeded. The exact SHA is `bebeea7bf9a167f884734209b27eb93403320be3`. The pinned `Cargo.lock` SHA-256 is `782b55d5f158079052d3e052b965df81b409f145625876bacaef703b8e34eeae`. The extracted Craft libraries archive used for source inspection matched revision `8fa4db64a9bb943520259ea95331a303ba788f21` and measured SHA-256 `accc5b3f86a2e93b24e84d44b761fa5b0cb81afd165ee58ff61d181fe9f3840c`. Cargo also obtained and pinned this dependency via Git.

Run commands in a separate temporary reference directory. This run used `/private/tmp/keys-phase01.NU4qBs`. Host was arm64 macOS 26.6 build 25G72, Apple Command Line Tools with macOS SDK 27.0. No Rust installation was on PATH at entry. Official arm64 rustup-init hash was checked against the matching published checksum and the minimal 1.95.0 toolchain was installed into the temporary workspace. Cargo reports 1.95.0 (f2d3ce0bd), rustc 1.95.0 (59807616e). [Cargo manifest](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/Cargo.toml) · [Lockfile](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/Cargo.lock)

```sh
research="$(mktemp -d /private/tmp/keys-phase01.XXXXXX)"
soundcraft_sha=bebeea7bf9a167f884734209b27eb93403320be3
craft_sha=8fa4db64a9bb943520259ea95331a303ba788f21
git init "$research/soundcraft"
git -C "$research/soundcraft" fetch --depth 1 https://github.com/storytold/soundcraft.git "$soundcraft_sha"
git -C "$research/soundcraft" checkout --detach FETCH_HEAD
git -C "$research/soundcraft" rev-parse HEAD
shasum -a 256 "$research/soundcraft/Cargo.lock"
curl --fail --location --max-time 120 --output "$research/craft-libs-8fa4db6.tar.gz" \\
  "https://codeload.github.com/storytold/craft-libs/tar.gz/$craft_sha"
shasum -a 256 "$research/craft-libs-8fa4db6.tar.gz"
tar -xzf "$research/craft-libs-8fa4db6.tar.gz" -C "$research"

export CARGO_HOME="$research/cargo" RUSTUP_HOME="$research/rustup" CARGO_TARGET_DIR="$research/target"
export PATH="$CARGO_HOME/bin:/usr/bin:/bin:/usr/sbin:/sbin"
curl --fail --location --output "$research/rustup-init" \\
  https://static.rust-lang.org/rustup/dist/aarch64-apple-darwin/rustup-init
curl --fail --location --output "$research/rustup-init.sha256" \\
  https://static.rust-lang.org/rustup/dist/aarch64-apple-darwin/rustup-init.sha256
(cd "$research" && awk '{ print $1 "  rustup-init" }' rustup-init.sha256 | shasum -a 256 -c -)
chmod u+x "$research/rustup-init"
"$research/rustup-init" -y --profile minimal --default-toolchain 1.95.0 --no-modify-path
cd "$research/soundcraft"
cargo metadata --locked --offline --no-deps --format-version 1
CARGO_NET_GIT_FETCH_WITH_CLI=true cargo fetch --locked --target aarch64-apple-darwin
export CARGO_NET_OFFLINE=true
cargo metadata --locked --offline --format-version 1 --filter-platform aarch64-apple-darwin \\
  > "$research/metadata-macos-resolved.json"
cargo test --locked --offline -p soundcraft-time -p soundcraft-midi -p soundcraft-dsp \\
  -p soundcraft-model -p soundcraft-interchange -p soundcraft-engine -p soundcraft-mix \\
  -p soundcraft-playback --lib --tests --jobs 8
cargo build --locked --offline -p soundcraft -p soundcraft-cli --jobs 8
```

The first ordinary `cargo fetch` attempt could not resolve GitHub for the egui fork. The network-authorized CLI Git fetch populated the pinned Cargo cache. Build and test commands used offline mode from that cache. Metadata resolved on Apple ARM64. Cargo warned about unused egui demo, inspection and system-font-provider patches. Upstream's interactive example is `cargo run --release -p soundcraft -- --demo`. That release GUI command was not run. Linux prerequisite packages are enumerated in [the pinned workflow](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/.github/workflows/ci.yml). Checkout source and original lockfile stayed separate from the experiments.

## Build and test results

| Run | Result and boundary |
|---|---|
| Unmodified pinned build | `cargo build --locked --offline -p soundcraft -p soundcraft-cli --jobs 8` succeeded in 4m 56s. Both arm64 Mach-O binaries reported 0.21.0 with `--version`. This run built the default dev configuration. |
| Unmodified pinned test attempt | The DSP suites passed **146 tests**, then the engine unit runner entered installed VST3 discovery and aborted with `Rust cannot catch foreign exceptions, aborting` (SIGABRT, Cargo exit 101). Multiple vendor initialization and macOS service errors preceded the abort. The individual vendor cause was not isolated. |
| Apple AU exact unit against unmodified pin | `cmd::clap::tests::audio_units_insert_by_id` failed with `unknown plugin au:aufx:bpas:appl` in both the managed sandbox and the separately approved retry. The source asserts Apple AUBandpass will be available. The reason for the failed lookup remains unresolved. |
| Fixture-only retry | A separate copy restricted CLAP and VST3 discovery to explicit fixture locations and skipped system Audio Component discovery. Its first broad run passed 475 engine unit cases before the expected Apple AU lookup assertion failed. A repeat filtering out that system-dependent test reported **1,087 passing core test cases** and exit 0. The real OS MIDI virtual-port test returned early because the service could not create a port. |
| Fixture-only host tests | **65 reported CLAP/VST3 test cases passed**, plus six editor or module lifecycle harnesses exited 0. The optional installed-plugin smoke body was disabled. Built-in fixture tests exercised bus capacity, timestamps, editor ownership, state restore and cleanup. |
| Fixture-only UI tests | **87 passed** across two filtered suites. The piano-roll tests covered bounded grid lines and clip-switch selection. The 85 edit-window cases covered timeline input, drag, scrolling, zoom, and accessible track controls. These were headless fixtures. |
| Workspace gates | Upstream `xtask layers` and `xtask assets` both exited 0 on the unmodified pin. |
| Fixture-only offline render example | Dev profile, eight tracks, two seconds of 48 kHz audio, 512-frame blocks, EQ and compression plus reverb on one quarter of the tracks. Reported 0.03 s elapsed, 68.3× realtime and peak 0.60. This was a synthetic offline run. |

On macOS the stock VST3 and CLAP search paths include system directories even when environment path overrides are supplied. A nested protective `sandbox-exec` profile was unavailable within the managed sandbox. The fixture-only retry below changed just the initial discovery sources in three registry files of the external copy. Explicit fixture scans and every upstream assertion remained present. The system-dependent AU lookup was subsequently run separately against the original checkout. The original checkout remained clean. [VST3 search](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/vst3-host/src/scan.rs#L38) · [CLAP search](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/clap-host/src/scan.rs#L15) · [AU unit](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/engine/src/cmd/clap.rs#L60)

```sh
cd "$research/soundcraft"
"$CARGO_TARGET_DIR/debug/soundcraft" --version
"$CARGO_TARGET_DIR/debug/soundcraft-cli" --version
cargo run --locked --offline -p xtask -- layers
cargo run --locked --offline -p xtask -- assets
# The exact run used the already-built engine unit binary from the Cargo log.
# Equivalent Cargo selection when reproducing the Apple-only lookup:
cargo test --locked --offline -p soundcraft-engine --lib -- \
  --exact cmd::clap::tests::audio_units_insert_by_id --nocapture

git clone --local --no-hardlinks "$research/soundcraft" "$research/fixture-only"
python3 - "$research/fixture-only" <<'PYTEST'
import pathlib
import sys
root = pathlib.Path(sys.argv[1])
for crate in ("clap-host", "vst3-host"):
    file = root / "crates" / crate / "src/registry.rs"
    original = file.read_text()
    old = "let mut dirs = paths::default_search_paths();"
    assert original.count(old) == 1
    file.write_text(original.replace(old, "let mut dirs = Vec::new(); // Phase 01 test isolation: scan only explicit fixture paths."))
file = root / "crates/au-host/src/registry.rs"
original = file.read_text()
old = "r.scanned = Some(list());"
assert original.count(old) == 1
file.write_text(original.replace(old, "r.scanned = Some(Vec::new()); // Phase 01 test isolation: skip system Audio Components."))
PYTEST
cd "$research/fixture-only"
cargo test --locked --offline -p soundcraft-time -p soundcraft-midi -p soundcraft-dsp \
  -p soundcraft-model -p soundcraft-interchange -p soundcraft-engine -p soundcraft-mix \
  -p soundcraft-playback --lib --tests --jobs 8 -- --nocapture
cargo test --locked --offline --no-fail-fast -p soundcraft-time -p soundcraft-midi -p soundcraft-dsp \
  -p soundcraft-model -p soundcraft-interchange -p soundcraft-engine -p soundcraft-mix \
  -p soundcraft-playback --lib --tests --jobs 8 -- --nocapture --skip cmd::clap::tests::audio_units_insert_by_id
cargo test --locked --offline -p soundcraft-clap-host -p soundcraft-vst3-host --lib --tests --jobs 8
cargo run --locked --offline -p soundcraft-mix --example render_bench --jobs 8 -- 8 2
cargo test --locked --offline -p soundcraft-ui-egui --lib --jobs 8 -- panels::midi_editor::tests
cargo test --locked --offline -p soundcraft-ui-egui --lib --jobs 8 -- edit_window::tests
```

No manual GUI operation, device latency/underrun capture, platform matrix, sanitizer run or real third-party editor/DSP qualification was performed. The version smoke prints metadata before creating a window. The fixture run is a discovery isolation experiment. Build and test logs in the temporary run directory are named `workspace-build.log`, `workspace-core-tests.log`, `workspace-apple-au.log`, `fixture-remaining.log`, `fixture-only-hosts.log`, `fixture-render-bench.log`, `fixture-ui-midi.log` and `fixture-ui-timeline.log`.

### Independently executed focused tests

A temporary workspace copied the unmodified `craft-time`, `craft-midi`, `soundcraft-time`, `soundcraft-midi` and `soundcraft-dsp` crate directories. Its root manifest specified the workspace package edition 2024, Rust 1.95, version 0.21.0, original license metadata, and path dependencies for the shared time/MIDI crates. The test resolver used a fresh scratch lock with direct dependencies set exactly to the SoundCraft lockfile versions listed below. This is focused source verification with a reduced dependency graph and default Cargo test profile, distinct from the pinned full workspace run.

| Suite | Passed |
|---|---:|
| Craft MIDI unit and integration | 74 |
| Craft time unit and integration | 86 |
| SoundCraft DSP unit and integration | 146 |
| SoundCraft MIDI unit and integration | 13 |
| SoundCraft time integration | 6 |
| **Total** | **325** |

```sh
ref="$research/soundcraft"
craft="$research/craft-libs-$craft_sha"
mkdir "$research/focused"
cp -R "$craft/crates/time" "$research/focused/craft-time"
cp -R "$craft/crates/midi" "$research/focused/craft-midi"
cp -R "$ref/crates/time" "$research/focused/soundcraft-time"
cp -R "$ref/crates/midi" "$research/focused/soundcraft-midi"
cp -R "$ref/crates/dsp" "$research/focused/soundcraft-dsp"
cd "$research/focused"
cat > Cargo.toml <<'TOML'
[workspace]
resolver = "3"
members = ["craft-time", "craft-midi", "soundcraft-time", "soundcraft-midi", "soundcraft-dsp"]
[workspace.package]
version = "0.21.0"
edition = "2024"
license = "MIT OR Apache-2.0"
rust-version = "1.95"
repository = "https://github.com/storytold/soundcraft"
[workspace.dependencies]
craft-time = { path = "craft-time" }
craft-midi = { path = "craft-midi" }
serde = { version = "=1.0.229", features = ["derive", "rc"] }
serde_json = { version = "=1.0.154", features = ["float_roundtrip"] }
thiserror = "=2.0.21"
log = "=0.4.34"
rustfft = "=6.4.1"
proptest = "=1.12.0"
[workspace.lints.rust]
unsafe_code = "forbid"
TOML
export CARGO_HOME="$research/focused-cargo" CARGO_TARGET_DIR="$research/focused-target"
CARGO_NET_OFFLINE=false cargo fetch --target aarch64-apple-darwin
cargo test --locked --offline --workspace --lib --tests --jobs 6
cat >> Cargo.toml <<'TOML'

[profile.release]
opt-level = 3
lto = "thin"
codegen-units = 16
debug = 0
TOML
cargo run --locked --offline --release -p soundcraft-dsp --example plugin_bench --jobs 6
```

The direct waveform fixture ran `rustc --edition=2024 --test "$craft/crates/audio/src/peaks.rs" -o "$research/waveform-fixture"` then the resulting executable. **1/1 passed**, comparing the min/max pyramid against direct queries. A direct MIDI smoke test used:

```sh
cat > "$research/midi-fixture.rs" <<EOF2
extern crate self as soundcraft_midi;
#[path = "$craft/crates/midi/src/sequence.rs"]
mod sequence;
pub use sequence::Note;
#[path = "$ref/crates/midi/src/rng.rs"]
mod rng;
pub use rng::XorShift;
#[path = "$ref/crates/midi/src/ops.rs"]
pub mod ops;
#[path = "$ref/crates/midi/tests/it/ops.rs"]
mod upstream;
EOF2
rustc --edition=2024 --test -A dead_code "$research/midi-fixture.rs" -o "$research/midi-fixture"
"$research/midi-fixture"
```

It passed **12/12**, duplicating the focused SoundCraft MIDI operation tests with the same pinned Note implementation. A separate added assertion ran as `midi-tie --exact phase01_exact_straight_grid_tie` and passed. It used the same harness, constructing one note at tick 120 with length 60, applying default `QuantizeOptions`, and checking `(start, length) == (0, 60)`. Keys' existing straight-grid source gives start 240, demonstrating a concrete compatibility difference. The optional serialization feature was disabled for both `rustc` harnesses. [Keys quantize expression](../../../src/project/MidiEditService.cpp#L77)

The focused DSP benchmark ran all 31 built-in processor entries at 48 kHz, stereo, 512 frames, about 10 seconds of simulated audio per entry. Its ratio is **elapsed wall time / rendered seconds × 100**, including sine input generation, labeled by upstream as a percentage of one core. Examples from the run were 7-band EQ 0.235%, plate reverb 0.190%, frequency shifter 0.316% and subtractive synth 0.101%. The harness does not emit percentiles, actual process CPU counters, RSS, hardware deadlines/underruns or allocations. These numbers are neither a comparison with Keys nor a project-mix benchmark. [Upstream DSP bench](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/dsp/examples/plugin_bench.rs)

### Platform and maturity limits

- macOS, Windows, Linux and FreeBSD have desktop packaging paths. The wasm app supplies browser services. macOS has Audio Components, native menus and platform editor paths. Windows has optional ASIO and its SDK build path. Wayland/X11, native child windows and graphics retain platform-specific caveats. FreeBSD has no working midir path here, and wasm has native-host stubs. CI delegates gates to a shared workflow at `@main`. The pinned workflow describes checks, while any past result needs a pinned run. Windows ARM64 coverage in the workflow is install/package/CLI smoke. [Desktop startup](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/apps/soundcraft/src/main.rs#L322) · [Playback features](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/playback/Cargo.toml) · [Web app](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/apps/soundcraft-web/src/main.rs) · [CI](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/.github/workflows/ci.yml) · [FreeBSD](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/.github/workflows/freebsd.yml) · [Windows ARM64](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/.github/workflows/windows-arm64.yml)
- Upstream labels the project pre-alpha. Source substantiates many real features, with open single-clock duplex/routing, physical MIDI output/sync, memory-bounded source playback and AU editor paths. Readiness percentages in upstream roadmap are estimates. An isolated build/test run does not complete the desktop or hardware gates. [Upstream roadmap](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/ROADMAP.md) · [Gaps](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/docs/gaps.md) · [Hardware parity](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/docs/hardware-parity.md)

## License and provenance

Pinned first-party SoundCraft and Craft libraries manifests declare **MIT OR Apache-2.0**. The root license texts and notices accompany both checkouts. File or nested terms override the scope of that general statement. The source candidates examined are SoundCraft's `crates/midi/src/ops.rs` and Craft libraries' `crates/audio/src/peaks.rs` and `crates/time/src/soundcraft/tempo.rs`. Their source headers and relevant manifests showed no separate candidate-file notice. A future translator should still confirm exact line/symbol origins, copyrights, notices and any changes since these pins. [SoundCraft MIT](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/LICENSE-MIT) · [SoundCraft Apache](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/LICENSE-APACHE) · [SoundCraft NOTICE](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/NOTICE) · [Craft libraries MIT](https://github.com/storytold/craft-libs/blob/8fa4db64a9bb943520259ea95331a303ba788f21/LICENSE-MIT) · [Craft libraries Apache](https://github.com/storytold/craft-libs/blob/8fa4db64a9bb943520259ea95331a303ba788f21/LICENSE-APACHE) · [Craft libraries NOTICE](https://github.com/storytold/craft-libs/blob/8fa4db64a9bb943520259ea95331a303ba788f21/NOTICE)

- For direct reuse and code-derived C++ translation, document the license option before integrating or distributing. For MIT source, include the copyright and permission notice in copies or substantial portions. For Apache-2.0 source/derivative distribution, include the license, identify modified files, retain pertinent notices, and carry applicable upstream NOTICE attribution where required. Apache-2.0's patent and trademark clauses have separate terms. For an independent implementation, retain a research and test-oracle record, and review any expression, fixtures or assets actually copied. [MIT text](https://opensource.org/license/mit) · [Apache-2.0 text](https://www.apache.org/licenses/LICENSE-2.0)
- The manifest/asset audit found separate ArtCraft mark terms, separate translation provenance, and web Noto Sans SC subset under SIL OFL 1.1. Bundled egui faces include MIT, OFL and Ubuntu Font Licence terms. The pinned egui fork is `b9770908e0f304896f9658d239a7b29cf8af1564`, while upstream NOTICE and attribution font links refer to the earlier `6d518fc...` tree. Resolve notices against the locked dependency if distributing any assets. A Keys source port can rely on its existing branding and UI assets. [SoundCraft attribution](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/ATTRIBUTION.md) · [Brand terms](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/docs/brand/LICENSE-brand.txt) · [Translation notice](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/crates/ui-egui/src/i18n/LICENSE-translations.txt) · [Web font license](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/assets/fonts/OFL.txt) · [Pinned font manifest](https://github.com/storytold/egui/blob/b9770908e0f304896f9658d239a7b29cf8af1564/crates/epaint_default_fonts/Cargo.toml)

### Dependency license audit

Parsed source package manifests and accompanying license/notice files. The registry archive set below was retrieved via `https://static.crates.io/crates/<name>/<name>-<version>.crate`, with SHA-256 checked against the respective pinned SoundCraft lockfile entry. Cargo metadata with the ARM64 macOS target filter also gave an inventory of reachable normal/build dependencies, inclusive of resolved workspace features. It reported 459 package nodes reachable from the desktop root and 317 from the CLI root. Package declarations are an inventory for rights review, distinct from a redistribution bill of materials. [Lockfile](https://github.com/storytold/soundcraft/blob/bebeea7bf9a167f884734209b27eb93403320be3/Cargo.lock)

| Area | Observed declarations and transfer implications |
|---|---|
| Timing, MIDI, persistence, media and shared UI | Craft libraries declares MIT OR Apache-2.0. Relevant crates inherit it. Pure note-target, time table and peak operations can be translated into standard C++ independently of Rust serialization, codecs and tooling. [Craft workspace](https://github.com/storytold/craft-libs/blob/8fa4db64a9bb943520259ea95331a303ba788f21/Cargo.toml) · [Time manifest](https://github.com/storytold/craft-libs/blob/8fa4db64a9bb943520259ea95331a303ba788f21/crates/time/Cargo.toml) · [MIDI manifest](https://github.com/storytold/craft-libs/blob/8fa4db64a9bb943520259ea95331a303ba788f21/crates/midi/Cargo.toml) · [Audio manifest](https://github.com/storytold/craft-libs/blob/8fa4db64a9bb943520259ea95331a303ba788f21/crates/audio/Cargo.toml) |
| Rust common/DSP | `serde` 1.0.229, `serde_json` 1.0.154, `thiserror` 1.0.69/2.0.21, `log` 0.4.34, `rayon` 1.12.0, `rustfft` 6.4.1 and test-only `proptest` 1.12.0 declare MIT OR Apache-2.0. Dependency metadata also includes Unicode notices such as `unicode-ident`. This suite adds no requirement for a new Keys runtime dependency. |
| Devices and host wrappers | `cpal` 0.18.2 declares Apache-2.0, `midir` 0.11.1 MIT, `coreaudio-rs` 0.14.2 MIT/Apache-2.0, and `libloading` 0.7.4/0.8.9/0.9.0 ISC. `clap-sys` 0.5.0 and `vst3` 0.3.0 carry MIT and Apache texts. `objc2` 0.5.3 and 0.6.5 declare MIT. Binding terms and vendor SDK, trademark and distribution policies need separate review. Opt-in `asio-sys` 0.4.0 declares Apache-2.0, while its build downloads a separately licensed ASIO SDK. |
| Media and distinct licenses | `symphonia` 0.6.1 carries MPL-2.0 as do its used codec/container packages. Another reachable MPL-2.0 declaration is `option-ext` 0.2.0. Review MPL source/notice obligations if distributing covered files or executables containing them. `zip` 9.1.3 declares MIT. `self_cell` 1.3.0 declares Apache-2.0 OR GPL-2.0-only. Retain the selected option with any proposed dependency. Distinct terms apply across the graph. |
| UI and packaging | Pinned egui/eframe code declares MIT OR Apache-2.0, with conjunctions covering embedded fonts. Pinned winit 0.30.13 declares Apache-2.0. The app's SDKS, drivers, brand, fonts and other packaged assets require their own check. [egui manifest](https://github.com/storytold/egui/blob/b9770908e0f304896f9658d239a7b29cf8af1564/Cargo.toml) · [winit manifest](https://github.com/storytold/winit/blob/a517b3846ee8457d84ee4975110bfda6797c44dc/Cargo.toml) |

The isolated algorithm candidates do not require the host, codec, graphics or other workspace packages. Resolve exact artifact-level obligations before any approved source port, new dependency, SDK, font or asset is distributed.

### Source-provenance record template

| Field | Record for each proposed port |
|---|---|
| Work and authorization | Keys spec/plan/ADR, approved reviewer/date/scope, decision and chosen approach |
| Origin | Repository URL, exact full commit, authored path/symbol/line range, immutable permalink, origin contributors and any upstream import lineage |
| Reuse method | Direct reuse, code-derived translation, independent implementation, or test vectors or assets only. Include details of what expression is reused |
| Rights | File-level SPDX/header, root and nested terms, chosen license for multi-license source, notice and copyright text destinations, modification markings |
| Dependencies and assets | Exact dependency/SDK/version and enabled features, check of included/generated code, separate asset, patent/trademark or redistribution conditions where relevant |
| Translation and validation | C++ paths and interfaces, ownership/lifetime changes, expected intentional differences, error/overflow tests, commands and results |
| Release disposition | License files/NOTICE/source distributions if required, plus reassessment triggers and unresolved questions |

No port-derived runtime artifacts were produced in Phase 01. The record template is for subsequent authorized work.
