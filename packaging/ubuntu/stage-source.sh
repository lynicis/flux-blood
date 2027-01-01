#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 3 || ! $1 =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo "usage: $0 vX.Y.Z TAGGED_CHECKOUT NEW_OUTPUT_DIR" >&2
    exit 2
fi

tag=$1
checkout=$2
repo=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
version=${tag#v}
tree=flux-blood-$version
mkdir -- "$3"
out=$(realpath -- "$3")
export BLOOD_TOOLCHAIN=local BLOOD_CPU=generic

mkdir "$out/$tree"
git -C "$checkout" archive "refs/tags/$tag" -- . ':!flux' ':!packaging' | tar -xf - -C "$out/$tree"
cd "$out/$tree"
manifest_version=$(sed -nE 's/^[[:space:]]*version:[[:space:]]*"([0-9]+\.[0-9]+\.[0-9]+)"[[:space:]]*$/\1/p' package.blood)
if [[ $manifest_version != "$version" ]]; then
    printf 'Tag %s does not match package.blood version %s\n' "$tag" "$manifest_version" >&2
    exit 1
fi
# v0.3.0 predates the tracked MIT license.
[[ -f LICENSE ]] || cp "$repo/LICENSE" LICENSE

mkdir blood-ir
blood --frozen build --release --emit ir --target x86_64-unknown-linux-gnu -o blood-ir/amd64
blood --frozen build --release --emit ir --target aarch64-unknown-linux-gnu -o blood-ir/arm64

blood_rev=427981f4d5a53da52eaa1f70b75170bd23c2de46
archive=$(mktemp "$out/blood-source.XXXXXX")
trap 'rm -f -- "$archive"' EXIT
curl -fsSL "https://codeload.github.com/anomalyco/blood/tar.gz/$blood_rev" -o "$archive"
printf '%s  %s\n' dfb8e56d2ba0c6db691c971b5eaff9f90c2eaffb21c30b80cf037b14817ba0a6 "$archive" | shasum -a 256 -c -
mkdir -p vendor/blood
tar -xzf "$archive" -C vendor/blood --strip-components 1 \
    "blood-$blood_rev/LICENSE" "blood-$blood_rev/THIRD-PARTY-NOTICES.md" \
    "blood-$blood_rev/UNICODE-LICENSE.txt" "blood-$blood_rev/compiler/llvm" \
    "blood-$blood_rev/std" "blood-$blood_rev/pkg/tar" "blood-$blood_rev/pkg/yaml"

COPYFILE_DISABLE=1 tar -cJf "$out/flux-blood_$version.orig.tar.xz" -C "$out" "$tree"
cp -R "$repo/packaging/debian" debian
