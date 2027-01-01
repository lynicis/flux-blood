"""Compare Flux, Dart and Flutter on disposable, local Dart projects."""

import argparse
import filecmp
import json
import os
from pathlib import Path
from statistics import median
import subprocess
from tempfile import TemporaryDirectory
from time import perf_counter_ns


FLUX = Path(__file__).resolve().parent / "bin" / "flux"
WARMUPS = 3
RUNS = 20
TESTS = 100


def package(path, name, dependencies=()):
    path.mkdir()
    manifest = f"name: {name}\nversion: 1.0.0\nenvironment: {{sdk: '^3.0.0'}}\n"
    if dependencies:
        manifest += "dependencies:\n"
        for dep in dependencies:
            manifest += f"  {dep}: {{path: ../{dep}}}\n"
    (path / "pubspec.yaml").write_text(manifest)


def measure(command, app, env, samples, iteration):
    start = perf_counter_ns()
    output = subprocess.check_output(command, cwd=app, env=env)
    elapsed = perf_counter_ns() - start
    if iteration >= WARMUPS:
        samples.append(elapsed / 1_000_000)
    return output


def benchmark(root, rust=None):
    runners = {"flux-blood": FLUX}
    if rust is not None:
        if filecmp.cmp(FLUX, rust, shallow=False):
            raise ValueError("Rust and Blood binaries are identical")
        runners["flux"] = rust
    commands = {name: (binary, "get") for name, binary in runners.items()}
    commands["dart"] = ("dart", "pub", "get")
    commands["flutter"] = ("flutter", "pub", "get")
    tools = list(commands)
    direct = [f"dep{i}" for i in range(10)]
    leaves = [f"leaf{i}" for i in range(10)]
    for dep, leaf in zip(direct, leaves):
        package(root / leaf, leaf)
        package(root / dep, dep, [leaf])
    # Flux implements package:test internally; only its package mapping is needed.
    package(root / "test", "test")
    expected = {"app", "test", *direct, *leaves}
    suite = "import 'package:test/test.dart';\nvoid main() {\n"
    suite += "".join(
        f"  test('square {i}', () {{ expect({i} * {i}, {i * i}); }});\n"
        for i in range(TESTS)
    ) + "}\n"

    results = {tool: ([], []) for tool in tools}
    tests = {tool: [] for tool in runners}
    for i in range(WARMUPS + RUNS):
        # Rotate the starting tool so none consistently runs first.
        offset = i % len(tools)
        for tool in tools[offset:] + tools[:offset]:
            env = dict(os.environ, CI="true", FLUTTER_SUPPRESS_ANALYTICS="true",
                       PUB_CACHE=str(root / f"{tool}-pub"), XDG_CACHE_HOME=str(root / f"{tool}-cache"))
            app = root / f"{tool}-app{i}"
            package(app, "app", direct)
            with (app / "pubspec.yaml").open("a") as manifest:
                manifest.write("dev_dependencies:\n  test: {path: ../test}\n")
            (app / "test").mkdir()
            (app / "test/square_test.dart").write_text(suite)

            lock = None
            for samples in results[tool]:
                measure(commands[tool], app, env, samples, i)
                current = (app / "pubspec.lock").read_bytes()
                if not current or (lock is not None and current != lock):
                    raise RuntimeError(f"{tool}: empty or changed lockfile")
                lock = current
                config = json.loads((app / ".dart_tool/package_config.json").read_text())
                if {p["name"] for p in config["packages"]} != expected:
                    raise RuntimeError(f"{tool}: incomplete dependency resolution")

            if tool in runners:
                command = (runners[tool], "test", "test/square_test.dart")
                output = measure(command, app, env, tests[tool], i)
                if output.count(b"[PASS]") != TESTS:
                    raise RuntimeError(f"{tool}: expected {TESTS} passing tests, got {output!r}")

    print(f"Median of {RUNS} runs after {WARMUPS} warm-ups")
    for tool, (first, repeat) in results.items():
        print(f"{tool}: first get {median(first):.2f} ms, repeat get {median(repeat):.2f} ms")
    for tool, times in tests.items():
        print(f"{tool}: {TESTS} tests {median(times):.2f} ms")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rust", type=Path, help="also benchmark this Rust flux executable")
    args = parser.parse_args()
    with TemporaryDirectory(prefix="flux-bench-") as directory:
        benchmark(Path(directory).resolve(), args.rust.resolve() if args.rust else None)
