#!/usr/bin/env bash
set -euo pipefail

format=${1:?expected DEB or RPM}
source_dir=$(cd "$(dirname "$0")/../.." && pwd)
cmake -S "$source_dir" -B package-build -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_SHARED_LIBS=ON -DBUILD_STATIC_LIBS=ON \
    -DBUILD_TOOLS=ON -DBUILD_TESTS=OFF
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' package-build/CMakeCache.txt)
if [[ -z "$version" || ( -n "${RELEASE_TAG:-}" && "$RELEASE_TAG" != "v$version" ) ]]; then
    echo "Tag ${RELEASE_TAG:-<none>} does not match project version $version" >&2
    exit 1
fi
cmake --build package-build --parallel 3
mkdir -p dist
cpack --config package-build/CPackConfig.cmake -G "$format" -B dist

case "$format" in
    DEB)
        apt-get install -y ./dist/iubpatch-{runtime,tools}-*-"$version".deb
        ;;
    RPM)
        dnf install -y ./dist/iubpatch-{runtime,tools}-*-"$version".rpm
        ;;
    *) exit 1 ;;
esac
cmake -DCLI=/usr/bin/iubpatch-cli -P "$source_dir/tests/test_cli.cmake"

case "$format" in
    DEB)
        apt-get install -y ./dist/iubpatch-dev-*-"$version".deb
        cpack --config package-build/CPackConfig.cmake -G TGZ -B dist
        ;;
    RPM)
        dnf install -y ./dist/iubpatch-devel-*-"$version".rpm
        ;;
esac
cmake -S "$source_dir/tests/consumer" -B installed-consumer -DCMAKE_BUILD_TYPE=Release
cmake --build installed-consumer --parallel 3
ctest --test-dir installed-consumer --output-on-failure --no-tests=error
