#!/usr/bin/env bash
set -euo pipefail

archives=("flux-$TAG-"{linux-x86_64.tar.gz,linux-arm64.tar.gz,macos-arm64.tar.gz,windows-x86_64.zip})
mkdir dist
cd dist
if gh release view "$TAG" --json id > /dev/null; then
  # Never replace an archive: package managers may have pinned its digest already.
  gh release download "$TAG" --pattern "flux-$TAG-*" --pattern 'SHA256SUMS*'
  for sums in SHA256SUMS*; do sha256sum -c "$sums"; done
  for archive in "${archives[@]}"; do
    if [[ ! -f $archive ]]; then
      cp "../built/$archive" .
      sha256sum "$archive" > "SHA256SUMS.$archive"
      gh release upload "$TAG" "$archive" "SHA256SUMS.$archive"
    fi
  done
else
  for archive in "${archives[@]}"; do cp "../built/$archive" .; done
  sha256sum "${archives[@]}" > SHA256SUMS
  gh release create "$TAG" --verify-tag --generate-notes "${archives[@]}" SHA256SUMS ../LICENSE
fi
# Compare every local package input with GitHub's digest, including newly uploaded files.
gh release view "$TAG" --json assets --jq '.assets[] | [.name,.digest] | @tsv' > ../assets
for archive in "${archives[@]}"; do
  grep -Fxq "$archive"$'\t'"sha256:$(sha256sum "$archive" | cut -d' ' -f1)" ../assets
done
