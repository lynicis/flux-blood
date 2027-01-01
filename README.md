# ![Flux — packages, tests, and scripts for Flutter and Dart](docs/assets/flux.png)

Flux is a native package manager and test runner written in [Blood](https://blood-lang.org/). It reads your existing `pubspec.yaml`, shares the pub cache, and keeps compatible versions from `pubspec.lock`.

## Install

The package is `flux-blood`; the command is `flux`. Remove any other installation that provides `flux` first.

| Channel | Install |
| --- | --- |
| Homebrew (Apple Silicon or Linux) | `brew install lynicis/tap/flux-blood` |
| Scoop (Windows x64) | `scoop bucket add lynicis https://github.com/lynicis/scoop-bucket` then `scoop install lynicis/flux-blood` |
| Chocolatey (Windows x64) | `choco install flux-blood` |
| Ubuntu 26.04 (amd64 or arm64) | `sudo add-apt-repository ppa:lynicis/flux-blood && sudo apt update && sudo apt install flux-blood` |
| npm | `npm install -g flux-blood` |

The npm package bundles binaries for Apple Silicon, Windows x64 and glibc Linux x64/arm64. Linux requires `libcurl.so.4`. Run `flux --version` to check the installation.

## Build from source

Install [Blood](https://github.com/anomalyco/blood#get-started) and the libcurl development headers. This project pins Blood `0.0.25` in [package.blood](package.blood).

From the repository root on macOS or Linux:

```sh
mkdir -p bin
blood build -o bin/flux
export PATH="$PWD/bin:$PATH"
flux --version
```

The `export` applies to the current shell. To keep Flux available, copy `bin/flux` to a directory on your `PATH`.

## Use it in a project

In a Flutter project, make sure `flutter` is on your `PATH` or set `FLUTTER_ROOT` to the SDK directory. Then run:

```sh
flux get              # Install dependencies and write .dart_tool/package_config.json
flux deps             # Show the resolved dependency tree
flux test             # Run the test suite
```

To run one file, use `flux test test/widget_test.dart`. To work from another directory, use `flux -C path/to/app get`.

### Manage dependencies

| Task | Command |
| --- | --- |
| Search pub.dev and inspect a package | `flux search http`, `flux info http` |
| Add a dependency or a dev dependency | `flux add http`, `flux add mocktail --dev` |
| Check for newer versions | `flux outdated` |
| Preview an upgrade, then apply it | `flux upgrade http --dry-run`, `flux upgrade http` |
| Remove a dependency | `flux remove http` |

Use `flux get --offline` when you have a lockfile and the packages are already cached. Use `flux get --dry-run` to preview resolution without writing files.

### Run standalone Dart tests

For a pure Dart project without an SDK, choose a target version that satisfies your project and its dependencies. If your tests import `package:test/test.dart`, include `test` in `dev_dependencies` before resolving:

```sh
flux get --dart-version 3.12.0
flux test test/calculator_test.dart
```

The built-in interpreter supports a subset of Dart and accepts one test file at a time. Flutter tests still require the Flutter SDK.

### Run project scripts

Run `flux init` to create a starter `flux.yaml`, then add commands under `scripts`:

```yaml
scripts:
  check: dart analyze && flux test
```

List scripts with `flux run --list` and run this one with `flux run check`. Unlike `flux test`, `flux run test` runs whatever command you named `test` in your configuration.

Run `flux --help` for the full command list. For help with a specific command, use `flux help get` or `flux help test`.

## Benchmarks

Median wall time relative to **flux-blood 0.3.1** on an Apple M5 running macOS 27.3.1. A value of 2× means the command took twice as long as flux-blood.

| Tool | First install (no lockfile) | Repeat (unchanged project) | 100 standalone Dart tests |
| --- | ---: | ---: | ---: |
| flux-blood 0.3.1 (Blood) | 1.00× | 1.00× | 1.00× |
| [flux 0.3.0 (Rust)](https://github.com/lynicis/flux/releases/tag/v0.3.0) | 1.01× | 1.17× | 1.11× |
| Dart 3.14.4 | 20.27× | 34.44× | — |
| Flutter 3.50.4 | 85.35× | 145.45× | — |

### Benchmark output

```text
Median of 20 runs after 3 warm-ups
flux-blood: first get 5.19 ms, repeat get 3.07 ms
flux: first get 5.24 ms, repeat get 3.59 ms
dart: first get 105.22 ms, repeat get 105.74 ms
flutter: first get 442.96 ms, repeat get 446.54 ms
flux-blood: 100 tests 3.60 ms
flux: 100 tests 3.98 ms
```

The first install differed by just 0.05 ms between the two Flux builds. Expect that order to vary between runs.

Each tool gets a fresh copy of the same pure Dart project per round, with 10 direct and 10 transitive path dependencies plus a local `test` dev dependency. The [benchmark](benchmark.py) uses separate temporary caches, rotates tool order and checks the resolved packages and lockfiles. Timings include CLI startup, not project setup or validation. This comparison does not measure registry downloads or Flutter builds.

The install columns measure `flux get`, `dart pub get` and `flutter pub get`. Only the two Flux runners execute `flux test test/square_test.dart`, with 100 arithmetic tests in one file.

### Reproduce the benchmark

Both Flux executables are named `flux`. Extract the Rust executable separately and make sure `dart` and `flutter` are on your `PATH`. With the [build prerequisites](#build-from-source) installed, run from the repository root:

```sh
mkdir -p bin
blood --frozen build --release -o bin/flux
python3 benchmark.py --rust /path/to/rust/flux
```

Omit `--rust` to compare only Blood, Dart and Flutter.
