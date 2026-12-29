#!/usr/bin/env bash
# Builds everything from a fresh clone, runs the tests that need no console, and makes the page out/web/index.html:
#   nix-shell --run ./build.sh
# BOARDS="..."          only these, and no page; default: all
# RESCUE_VERSION=TEXT   what the TV and the page call this build; default: from git
# PICO_SDK=DIR          another pico-sdk checkout than Modxo's own
set -euo pipefail
export LC_ALL=C # the kernel is linked in sorted order: the same everywhere
cd "$(dirname "$0")"
ALL="rp2040_zero_tiny official_pico xiao_rp2040 yd_rp2040"
BOARDS=${BOARDS:-$ALL}
PICO_SDK=${PICO_SDK:-$PWD/modxo/external/pico-sdk}
RESCUE_VERSION=${RESCUE_VERSION:-$(git describe --tags --always --dirty 2>/dev/null || echo dev)}
export RESCUE_VERSION
quiet() { "${@:2}" > "$1" 2>&1 || { tail -30 "$1"; echo "failed; all of it: $1"; exit 1; }; }

./setup.sh
mkdir -p out/llvm out/flasher out/app
for tool in clang clang++ lld lld-link ld.lld llvm-ar llvm-lib llvm-objcopy llvm-objdump llvm-nm llvm-readobj llvm-dlltool llvm-rc; do # OXOS and XODK want LLVM 21 in one folder
    path=$(command -v $tool) || { echo "$tool is missing: use nix-shell"; exit 1; }
    ln -sfn "$path" out/llvm/$tool
done
ln -sfn "$(command -v llvm-nm)" out/llvm/nm
ln -sfn . out/llvm/bin # XODK wants them in bin/
LLVM=$PWD/out/llvm

echo "== flasher"
for test in tsop_flash_test progress_test; do
    c++ -std=c++20 -O2 -Wall -Wextra flasher/$test.cpp -o out/flasher/$test
    out/flasher/$test
done
"$LLVM/clang++" --target=i386-elf -std=c++20 -march=pentium3 -mno-sse -mno-mmx -mno-80387 -mno-implicit-float -Os -ffreestanding -fno-pic -fno-exceptions \
    -fno-rtti -fno-builtin -fno-stack-protector -Wall -Wextra -Wno-unused-function -c flasher/tsop_flasher.cpp -o out/flasher/tsop_flasher.o
"$LLVM/ld.lld" -m elf_i386 -T flasher/tsop_flasher.ld out/flasher/tsop_flasher.o -o out/flasher/tsop_flasher.elf
"$LLVM/llvm-objcopy" -O binary out/flasher/tsop_flasher.elf out/flasher/tsop_flasher.bin
"$LLVM/clang" --target=i386-elf -c flasher/rescue_loader.S -o out/flasher/rescue_loader.o
"$LLVM/llvm-objcopy" -O binary out/flasher/rescue_loader.o out/flasher/rescue_loader.bin # position independent

echo "== kernel"
quiet out/xodk.log make -s -C oxos/kernel xodk # downloads it once
PATH="$LLVM:$PATH" SOURCE_DATE_EPOCH=1766600000 quiet out/oxos.log make -s -j"$(nproc)" -C oxos/kernel LLVM="$LLVM" SELFTEST=0 SERIAL=0 \
    BUILD=../build/kernel/quiet ../build/kernel/quiet/bios_256k.bin

echo "== program for the TV"
[ "$(cat out/app/version 2>/dev/null)" = "$RESCUE_VERSION" ] || { echo "$RESCUE_VERSION" > out/app/version; touch app/main.cpp; }
make --no-print-directory -C app XODK_LLVM="$LLVM"

echo "== firmware"
cargo build --release --quiet --locked --manifest-path packer/Cargo.toml
for board in $BOARDS; do
    dir=out/modxo_$board
    grep -qsF "PICO_SDK_PATH:PATH=$PICO_SDK" "$dir/CMakeCache.txt" || rm -rf "$dir" # CMake does not take another SDK
    quiet "$dir.log" cmake -S modxo -B "$dir" -DPICO_SDK_PATH:PATH="$PICO_SDK" -DPICO_NO_PICOTOOL=1 -DMODXO_PINOUT="$board" -DPICO_BOARD=pico -DCMAKE_BUILD_TYPE=Release
    quiet "$dir.log" cmake --build "$dir" -j"$(nproc)"
    packer/target/release/prom-pack image --layout modxo --boot oxos/build/kernel/quiet/bios_256k.bin --xbe out/app/xbox/default.xbe \
        --modxo "$dir/modxo_$board.bin" --chip rp2040 --out "out/app/tsop_rescue_$board.bin"
done

[ "$BOARDS" = "$ALL" ] || exit 0
echo "== page"
python3 web/build.py
node web/test.mjs
