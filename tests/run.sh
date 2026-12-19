set -eo pipefail
cd "$(dirname "$0")/.."
dev="${TDECK_DEV:-$HOME/tdeck-dev}"
mkdir -p "$dev/shots" "$dev/qemu/main"
gcc -std=gnu17 -Wall -Wextra -Werror -Imain -fsanitize=undefined,address -g tests/qemu/main/runner.c -o "$dev/shots/check"
(cd "$dev/shots"; ./check | tee host.log)
cp -r tests/qemu/. "$dev/qemu/"
cp main/*.h "$dev/qemu/main/"
cd "$dev/qemu"
source "${IDF_PATH:-$dev/esp-idf-v5.5.2}/export.sh" >/dev/null
export IDF_TARGET=esp32s3
idf.py build > "$dev/emubuild.log" 2>&1 || { tail -20 "$dev/emubuild.log"; exit 1; }
cd build
esptool.py --chip esp32s3 merge_bin -o emu.bin --fill-flash-size 4MB 0x0 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0x10000 decktest.bin
qemu="${QEMU:-qemu-system-xtensa}"
if [ -x "$dev/emutools/qemu/bin/qemu-system-xtensa" ]; then qemu="$dev/emutools/qemu/bin/qemu-system-xtensa"; fi
timeout 8s "$qemu" -machine esp32s3 -nographic -drive file=emu.bin,if=mtd,format=raw -no-reboot > "$dev/shots/qemu.log" 2>&1 || test $? = 124
cd "$dev/shots"
grep -E 'FRAME |PASS ' qemu.log | tr -d '\r' > frames.log
diff -u host.log frames.log
cat frames.log
