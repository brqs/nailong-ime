#!/usr/bin/env bash
# Verify the Windows artifact for the current commit. Publish only on request.
set -euo pipefail
cd "$(dirname "$0")/.."
repo=brqs/nailong-ime
sha=$(git rev-parse HEAD)
tag="v$(node -p "require('./extension/manifest.json').version")"
run=$(gh run list --repo "$repo" --workflow windows.yml --branch main \
  --event push --commit "$sha" --limit 1 --json databaseId -q '.[0].databaseId // empty')
if [[ -z "$run" ]]; then
  echo "No Windows push build for $sha" >&2
  exit 1
fi
gh run watch "$run" --repo "$repo" --interval 8 --exit-status
dest="dist/$sha"
mkdir -p "$dest"
gh run download "$run" --repo "$repo" --name Nailong --dir "$dest"
(
  cd "$dest"
  tr -d '\r' < SHA256SUMS.txt | shasum -a 256 -c -
  unzip -tq Nailong-browser.zip
  unzip -p Nailong-browser.zip manifest.json | node -e '
    const manifest = JSON.parse(require("node:fs").readFileSync(0, "utf8"))
    if ("v" + manifest.version !== process.argv[1]) process.exit(1)
  ' "$tag"
)
if [[ ${1:-} == "--publish" ]]; then
  gh release create "$tag" --repo "$repo" --target "$sha" \
    --title "奶龙输入助手 $tag" --notes-file RELEASE.md \
    "$dest/Nailong.exe" "$dest/Nailong-browser.zip" "$dest/SHA256SUMS.txt"
  gh release view "$tag" --repo "$repo" --json url,assets --jq '.url, .assets[].url'
fi
