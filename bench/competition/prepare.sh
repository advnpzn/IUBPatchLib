#!/usr/bin/env bash
set -euo pipefail

project=$(cd "$(dirname "$0")/../.." && pwd)
work=$(realpath -m "${1:-$project/build/speed}")
adapters="$project/bench/competition/adapters"
mkdir -p "$work"

checkout() {
    local name=$1 url=$2 revision=$3
    if [[ ! -d "$work/$name/.git" ]]; then
        git init -q "$work/$name"
        git -C "$work/$name" remote add origin "$url"
        git -C "$work/$name" fetch --depth 1 origin "$revision"
        git -C "$work/$name" checkout -q --detach FETCH_HEAD
    fi
    [[ $(git -C "$work/$name" rev-parse HEAD) == "$revision" ]]
}

checkout flips https://github.com/Sir-Walrus/Flips.git ff216a75df0987047a67d7923567dc4482ce07ac
checkout go-rom https://github.com/olsonb97/RomPatcher.go.git e12c9ba012daa37084851c219c7fa0a82542fa4f
checkout rust-rom https://github.com/ddCeka/rompatcher.git 908323f9aa771389c7d2b0cce9471b1a795c98bd
checkout js-rom https://github.com/marcrobledo/RomPatcher.js.git 4f17297cd1dc0835a0b0747497fa15f5f63f1623

cmake -S "$project" -B "$work/release" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_SHARED_LIBS=ON -DBUILD_STATIC_LIBS=OFF -DBUILD_TESTS=OFF -DBUILD_TOOLS=ON
cmake --build "$work/release" --parallel 4
"${CC:-cc}" -O2 "$adapters/launch.c" -o "$work/launch"
"${CXX:-c++}" -O3 -std=c++20 -I"$project/include" -I"$work/release/include" \
    "$adapters/resident.cc" -L"$work/release/src" -liubpatch -Wl,-rpath,"$work/release/src" -o "$work/mem-ours"
make -C "$work/flips" TARGET=cli CFLAGS='-O3 -DNDEBUG'
"${CXX:-c++}" -O3 -std=c++20 -DUSE_FLIPS -ffunction-sections -fdata-sections -I"$work/flips" \
    "$adapters/resident.cc" "$work"/flips/{libips,libups,libbps,crc32}.cpp -Wl,--gc-sections -o "$work/mem-flips"
(
    cd "$work/go-rom"
    go build -o "$work/go-cli" ./cmd/rompatcher
    go build -o "$work/mem-go" "$adapters/resident.go"
)
(
    cd "$work/rust-rom"
    export CARGO_TARGET_DIR="$work/rusttarget" CARGO_PROFILE_RELEASE_OPT_LEVEL=3
    mkdir -p crates/cli/examples
    cp "$adapters/resident.rs" crates/cli/examples/iub_bench.rs
    cargo build --locked --release -p rompatcher-cli --bin rompatcher --example iub_bench
)
(
    cd "$work/js-rom"
    cp "$adapters/node-lock.json" package-lock.json
    npm ci --no-audit --no-fund --ignore-scripts
)
