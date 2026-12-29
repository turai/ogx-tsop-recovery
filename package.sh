#!/usr/bin/env bash
# The zip for a release, after build.sh: package.sh VERSION -> out/release/tsop-rescue-VERSION.zip: the page, the guides and the licences of all that is in the page
set -euo pipefail
cd "$(dirname "$0")"
version=$1 dir=out/release/tsop-rescue-$1
rm -rf "$dir" "$dir.zip"; mkdir -p "$dir/licenses"
grep -q "Version $version\." out/web/index.html || { echo "out/web/index.html is another version: RESCUE_VERSION=$version ./build.sh"; exit 1; }
mkdir "$dir/docs"
cp out/web/index.html README.md LICENSE "$dir/"
cp -r docs/*.md docs/images "$dir/docs/"
xodk=$(echo oxos/third_party/xodk_v*/)
cp oxos/LICENSE "$dir/licenses/oxos.txt"
cp oxos/THIRD_PARTY_NOTICES.md "$dir/licenses/oxos-third-party.md" # Intel's microcode, Cromwell
cp modxo/LICENSE "$dir/licenses/modxo.txt"
cp modxo/external/pico-sdk/LICENSE.TXT "$dir/licenses/pico-sdk.txt"
cp modxo/external/pico-sdk/lib/tinyusb/LICENSE "$dir/licenses/tinyusb.txt"
cp "$xodk/LICENSE" "$dir/licenses/xodk.txt"
cp -r "$xodk/xodk/LICENSES" "$dir/licenses/xodk-third-party"
(cd out/release && python3 -m zipfile -c "tsop-rescue-$version.zip" "tsop-rescue-$version")
ls -l "$dir.zip"
