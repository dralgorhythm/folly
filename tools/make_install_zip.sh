#!/usr/bin/env bash
# The package a user puts on their own card: a release build (no debug mailbox), every preset, the wavetable bank pack, the kits, the phrases, our own sample
# packs (Sample/), the instructions and the licences. Two runs from one commit give the same zip. Not the stock samples: every Drumboy's card has them, and the install leaves them where they are.
#   tools/make_install_zip.sh [out.zip]     default: web/www/downloads/folly-VERSION-install.zip, where the site offers it; the version in docs/VERSION.txt. Needs ARM_GNU_ROOT, as the firmware build does
set -eu
cd "$(dirname "$0")/.."
version=$(cat docs/VERSION.txt)
out=${1:-web/www/downloads/folly-$version-install.zip}
mkdir -p "$(dirname "$out")"
out=$(cd "$(dirname "$out")" && pwd)/$(basename "$out")
build=firmware/build-release
commit=$(tools/commit.sh)
cmake -S firmware -B "$build" -DDBOY_DEBUG_HOOK=OFF >/dev/null
cmake --build "$build" -j8 >/dev/null
if [ ! -e content/data/banks/BANKS.NPK ]; then   # the bank pack is not in git: its baker is one of the host programs
    cmake -S tests -B tests/build >/dev/null
    cmake --build tests/build -j8 --target bake_banks >/dev/null
fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 tools/make_sd_content.py "$tmp" >/dev/null
rm -f "$tmp/Drumboy_Pro_Fw_Folly.bin"   # a card's image left in firmware/build by an earlier hand build: a release holds the one made here, alone
file=${version//./_}   # 1_0, as the stock files are named (the file name has a limit: see make_sd_firmware.py)
python3 tools/make_sd_firmware.py "$build/dboy_cathode.bin" "$tmp/Drumboy_Pro_Fw_Folly_$file.bin"
# Notepad and every other text reader take CRLF
sed "s/@VERSION@/$version/g; s/@FILE@/$file/g" docs/INSTALL.txt | sed 's/$/\r/' > "$tmp/INSTALL.txt"
# the website's LICENSES.txt, then the long texts that only the firmware needs: Apache 2.0 (CMSIS, the device headers) and the screen fonts' OFL
{ cat web/www/LICENSES.txt
  printf '\n\nThis package was built from commit %s of that source code.\n' "$commit"
  printf '\n\nThe Apache License 2.0 (CMSIS, by Arm Limited; the STM32H7 device headers, by STMicroelectronics)\n\n'; cat firmware/platform/Drivers/CMSIS/LICENSE.txt
  printf '\n\nThe screen font Chakra Petch\n\n'; cat tools/fonts/OFL-ChakraPetch.txt
  printf '\n\nThe screen font IBM Plex Mono\n\n'; cat tools/fonts/OFL-IBMPlexMono.txt
  printf '\n\nThe C library, newlib\n\n'; cat firmware/LICENSE.newlib
} | sed 's/$/\r/' > "$tmp/LICENSES.txt"
sed 's/$/\r/' LICENSE > "$tmp/COPYING.txt"
rm -f "$out"
tools/zip_same.sh "$tmp" "$out"
ls -l "$out"
