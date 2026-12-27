#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the binaries from the same source snapshot that accompanies them.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ $(rpm --eval '%dist') != .el9 || $(uname -m) != x86_64 ]]; then
    echo "Build this release on an x86_64 EL9 host." >&2
    exit 1
fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp"/{source,artifacts}
# Include new project files even when they have not been committed yet.
tar -cf - CMakeLists.txt LICENSE README.md .gitignore .gitattributes \
    cmake/*.cmake src/*.cpp src/*.h tests/*.cpp tests/*.h tests/fixtures/*/*.inp \
    docs/*.md examples/README.md examples/*/*.{inp,dat,frd} examples/*/*.12d \
    packaging/*.{sh,desktop,svg,md} | tar -xf - -C "$tmp/source"
cmake -S "$tmp/source" -B "$tmp/build" -G Ninja "$@" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_INSTALL_DOCDIR=share/doc/ccxvis \
    -DCCXVIS_BUILD_GUI=ON -DCCXVIS_QT_MAJOR=5 -DCCXVIS_PARAVIEW_VTK_ROOT=/usr \
    -DBUILD_TESTING=ON -DCCXVIS_PACKAGE_EL9=ON
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$tmp/build/CMakeCache.txt")
dest="$PWD/dist/$version"
if [[ -z $version || -e $dest ]]; then
    echo "Choose a new release version or move the existing $dest first." >&2
    exit 1
fi
tar -C "$tmp" --transform="s,^source,ccxvis-$version," -czf "$tmp/artifacts/ccxvis-$version-source.tar.gz" source
cmake --build "$tmp/build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
ctest --test-dir "$tmp/build" --output-on-failure
(
    cd "$tmp/build"
    cpack -G RPM -B "$tmp/packages"
    cpack -G TGZ -B "$tmp/packages" -D CPACK_PACKAGING_INSTALL_PREFIX=/
)
cp "$tmp"/packages/*.{rpm,tar.gz} "$tmp/artifacts/"
"$tmp/source/packaging/check-binaries.sh" "$tmp/artifacts" "$version"
(cd "$tmp/artifacts" && sha256sum *.rpm *.tar.gz > SHA256SUMS)
mkdir -p dist
mv -T "$tmp/artifacts" "$dest"
echo "Release ready in $dest"
