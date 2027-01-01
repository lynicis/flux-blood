#!/usr/bin/env bash
set -euo pipefail

tag=$1
version=${tag#v}
base="https://github.com/lynicis/flux-blood/releases/download/$tag"
sha() { sha256sum "dist/flux-$tag-$1" | cut -d' ' -f1; }
windows=$(sha windows-x86_64.zip)

sed -e "s/@VERSION@/$version/g" \
    -e "s/@MACOS_ARM@/$(sha macos-arm64.tar.gz)/g" \
    -e "s/@LINUX_ARM@/$(sha linux-arm64.tar.gz)/g" \
    -e "s/@LINUX_X64@/$(sha linux-x86_64.tar.gz)/g" \
    packaging/homebrew/flux-blood.rb > dist/flux-blood.rb

jq -n --arg version "$version" --arg hash "$windows" --arg url "$base/flux-$tag-windows-x86_64.zip" '{
  "$schema": "https://raw.githubusercontent.com/ScoopInstaller/Scoop/master/schema.json",
  version: $version,
  description: "Native package manager and test runner for Flutter and Dart written in Blood",
  homepage: "https://github.com/lynicis/flux-blood",
  license: "MIT",
  architecture: {"64bit": {url: $url, hash: $hash}},
  bin: "flux.exe"
}' > dist/flux-blood.json

bash packaging/npm/pack.sh "$tag" "$PWD/dist"
