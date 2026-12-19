set -eo pipefail
src="$PWD"
dev="${TDECK_DEV:-$HOME/tdeck-dev}"
mkdir -p "$dev/app" "$src/dist"
cp -r main CMakeLists.txt sdkconfig.defaults "$dev/app/"
if test -f dependencies.lock; then cp dependencies.lock "$dev/app/"; fi
cd "$dev/app"
source "${IDF_PATH:-$dev/esp-idf-v5.5.2}/export.sh"
export IDF_TARGET=esp32s3
idf.py build
esptool.py --chip esp32s3 image_info build/WiFrog.bin
grep -q '^CONFIG_TINYUSB_NET_MODE_NCM=y' sdkconfig
grep -q '^CONFIG_BRIDGE_STATION_CANCEL_AUTO_CONNECT_WHEN_DISCONNECTED=y' sdkconfig
grep -q '^# CONFIG_ESP_WIFI_NVS_ENABLED is not set' sdkconfig
bytes=$(wc -c < build/WiFrog.bin)
echo "Image: $bytes bytes, change: $((bytes-734336)) bytes"
test "$bytes" -le 742528 || { echo "8 KiB growth budget exceeded"; exit 1; }
cp dependencies.lock "$src/"
cp build/WiFrog.bin "$src/dist/WiFrog.bin"
sha256sum "$src/dist/WiFrog.bin"
