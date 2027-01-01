#!/usr/bin/env bash
set -euo pipefail

repo=$1
path=$2
file="dist/${path##*/}"
endpoint="repos/lynicis/$repo/contents/$path"
# Listing the directory distinguishes a new package from a failed API request.
dir=${path%/*}
if [[ $dir == "$path" ]]; then dir=''; else dir="/$dir"; fi
sha=$(gh api "repos/lynicis/$repo/contents$dir" --jq ".[] | select(.path == \"$path\").sha")
if [[ $sha != "$(git hash-object "$file")" ]]; then
  jq -n --arg sha "$sha" --arg content "$(openssl base64 -A -in "$file")" --arg tag "$TAG" \
    '{message: ("flux-blood " + $tag), content: $content} + (if $sha == "" then {} else {sha: $sha} end)' |
    gh api --silent --method PUT "$endpoint" --input -
fi
gh api "$endpoint" --jq .content | base64 -d | cmp - "$file"
