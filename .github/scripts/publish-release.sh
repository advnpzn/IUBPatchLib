#!/usr/bin/env bash
set -euo pipefail

tag=${RELEASE_TAG:?}
version=${tag#v}
arch=x86_64
deb=(iubpatch-{runtime,dev,tools}-"$arch-$version.deb")
rpm=(iubpatch-{runtime,devel,tools}-"$arch-$version.rpm")
tarball="iubpatch-$arch-$version.tar.gz"
assets=("${deb[@]}" "${rpm[@]}" "$tarball")
root=$PWD
cd dist
sha256sum "${assets[@]}" > SHA256SUMS.txt
assets+=(SHA256SUMS.txt)

# A published release keeps its original binaries, including on a rebuild.
draft=$(gh release view "$tag" --json isDraft --jq .isDraft) || draft=missing
if [[ $draft == false ]]; then
    available=$(gh release view "$tag" --json assets --jq '.assets[].name')
    for asset in "${assets[@]}"; do
        grep -Fxq "$asset" <<<"$available" || { echo "Published release lacks $asset" >&2; exit 1; }
    done
    exit 0
fi

notes="$RUNNER_TEMP/iubpatch-release.md"
: > "$notes"
if [[ -f "$root/.github/release-notes/$tag.md" ]]; then
    cat "$root/.github/release-notes/$tag.md" >> "$notes"
fi
url="$GITHUB_SERVER_URL/$GH_REPO/releases/download/$tag"
cat >> "$notes" <<MARKDOWN

## Linux packages

| x86_64 download | Ubuntu 24.04 (DEB) | Rocky Linux 9 (RPM) |
| --- | --- | --- |
| Shared library | [Runtime]($url/${deb[0]}) | [Runtime]($url/${rpm[0]}) |
| C++ headers, static library, CMake and pkg-config files | [Development]($url/${deb[1]}) | [Development]($url/${rpm[1]}) |
| Command-line patcher | [CLI]($url/${deb[2]}) | [CLI]($url/${rpm[2]}) |

Download the runtime plus the CLI or development package for your distribution. From the download directory, install the CLI with:

\`\`\`sh
# Ubuntu
sudo apt install ./${deb[0]} ./${deb[2]}
# Rocky Linux
sudo dnf install ./${rpm[0]} ./${rpm[2]}
\`\`\`

For C++ development, substitute the development package for the CLI in the same command.
The [tar archive]($url/$tarball) contains all three components from the Ubuntu build.
The [SHA-256 manifest]($url/SHA256SUMS.txt) covers every binary download. To verify the files in your download directory, run \`sha256sum --check --ignore-missing SHA256SUMS.txt\`.
MARKDOWN

if [[ $draft == missing ]]; then
    gh release create "$tag" --draft --verify-tag --title "IUBPatchLib $tag" --notes-file "$notes"
fi
gh release upload "$tag" "${assets[@]}" --clobber
gh release edit "$tag" --notes-file "$notes" --draft=false
