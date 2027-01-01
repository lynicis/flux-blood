#!/usr/bin/env bash
set -euo pipefail

version=$1
api=https://api.launchpad.net/1.0
archive=$api/~lynicis/+archive/ubuntu/flux-blood
series=$api/ubuntu/resolute

entries() {
    curl -fsS --max-time 15 "$@" | jq -ce '.entries | arrays'
}

sources=$(entries -G "$archive" \
    --data-urlencode ws.op=getPublishedSources --data-urlencode source_name=flux-blood \
    --data-urlencode "version=$version" --data-urlencode exact_match=true \
    --data-urlencode "distro_series=$series")
if [[ $sources == '[]' ]]; then
    # Accepted uploads can be visible in the queue before they have a source publication.
    uploads=$(entries -G "$series" \
        --data-urlencode ws.op=getPackageUploads --data-urlencode name=flux-blood \
        --data-urlencode "version=$version" --data-urlencode exact_match=true \
        --data-urlencode "archive=$archive")
    case $(jq -r '.[0].status // "Missing"' <<<"$uploads") in
        Missing) echo missing ;;
        New|Unapproved|Accepted|Done)
            jq -r '.[0] | "Launchpad upload queue: \(.status)"' <<<"$uploads" >&2
            echo pending
            ;;
        *) jq -r '.[0] | "Launchpad upload did not succeed: \(.status)"' <<<"$uploads" >&2; exit 1 ;;
    esac
    exit
fi

source=$(jq -er '.[0].self_link' <<<"$sources")
status=$(jq -er '.[0].status' <<<"$sources")
printf 'Launchpad source %s: %s (%s)\n' "$version" "$status" "$source" >&2
case $status in
    Pending|Published|Superseded) ;;
    *) exit 1 ;;
esac

builds=$(entries "$source?ws.op=getBuilds")
jq -r '.[] | "  \(.arch_tag): \(.buildstate) (\(.web_link))"' <<<"$builds" >&2
jq -e 'all(.[]; .buildstate | IN("Needs building", "Currently building", "Gathering build output", "Uploading build", "Successfully built"))' <<<"$builds" > /dev/null || exit 1
if [[ $status != Pending ]] && jq -e '[.[] | select(.buildstate == "Successfully built") | .arch_tag] | index("amd64") != null and index("arm64") != null' <<<"$builds" > /dev/null; then
    echo published
else
    echo pending
fi
