#!/usr/bin/env bash
# Check installed payloads without a display, root access or a modified loader path.
set -euo pipefail
release=$(realpath "${1:?Supply the release directory}")
version=${2:?Supply the expected version}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp"/{rpm,archive}
rpmfile="$release/ccxvis-$version-1.el9.x86_64.rpm"
rpm -K "$rpmfile"
rpm2cpio "$rpmfile" | (cd "$tmp/rpm" && cpio -id --quiet --no-absolute-filenames)
tar -xzf "$release/ccxvis-$version-el9-x86_64.tar.gz" --strip-components=1 -C "$tmp/archive"
for prefix in "$tmp/rpm/usr" "$tmp/archive"; do
    bin="$prefix/bin/ccxvis"
    [[ $(env -i PATH=/usr/bin:/bin "$bin" --version) == "CCXVis $version" ]]
    env -i PATH=/usr/bin:/bin "$bin" --batch-help > "$tmp/help"
    grep -q 'CCXVis Batch' "$tmp/help"
    env -i PATH=/usr/bin:/bin ldd -r "$bin" > "$tmp/libs" 2>&1
    if grep -E 'not found|undefined symbol' "$tmp/libs"; then exit 1; fi
    test -s "$prefix/share/doc/ccxvis/batch.md"
    test -s "$prefix/share/applications/ccxvis.desktop"
    test -s "$prefix/share/icons/hicolor/scalable/apps/ccxvis.svg"
    test -s "$prefix/share/licenses/ccxvis/LICENSE"
    test -s "$prefix/share/ccxvis/examples/01-plate/plate.frd"
    echo "Verified $bin"
done
