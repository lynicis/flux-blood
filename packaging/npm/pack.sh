#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 2 || ! $1 =~ ^v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]]; then
  printf 'Usage: bash packaging/npm/pack.sh vX.Y.Z DIST\n' >&2
  exit 2
fi

tag=$1
version=${tag#v}
dist=$(cd -- "$2" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export NPM_CONFIG_CACHE="$tmp/cache" NPM_CONFIG_USERCONFIG="$tmp/npmrc"

package="$tmp/package"
vendor="$package/vendor"
mkdir -p "$vendor" "$tmp/smoke"
cp -R packaging/npm/bin "$package/"
cp packaging/npm/package.json LICENSE "$package/"

for platform in macos-arm64:darwin-arm64 linux-arm64:linux-arm64 linux-x86_64:linux-x64; do
  target="$vendor/${platform#*:}"
  mkdir "$target"
  tar -xzf "$dist/flux-$tag-${platform%:*}.tar.gz" -C "$target" flux
done
unzip -q "$dist/flux-$tag-windows-x86_64.zip" -d "$vendor/win32-x64"

cd "$package"
npm pkg set "version=$version"
npm pack --offline --ignore-scripts --pack-destination "$tmp"

filename="flux-blood-$version.tgz"
cd "$tmp/smoke"
npm install --offline --ignore-scripts --no-audit --no-fund --no-package-lock "$tmp/$filename"
flux=./node_modules/.bin/flux
if ! reported=$("$flux" --version) || [[ $reported != "flux $version" ]]; then
  printf 'Expected flux --version to exit 0 and print "flux %s"; got "%s"\n' "$version" "$reported" >&2
  exit 1
fi
status=0
"$flux" > usage.log 2>&1 || status=$?
if [[ $status != 2 ]]; then
  cat usage.log >&2
  printf 'Expected flux with no arguments to exit 2; got %s\n' "$status" >&2
  exit 1
fi

mv -- "$tmp/$filename" "$dist/$filename"
