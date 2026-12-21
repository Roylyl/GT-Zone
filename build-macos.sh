#!/bin/sh
set -eu
cd "$(dirname "$0")"
case "${1:-build}" in
    build|install|dmg) ;;
    *) echo "Usage: $0 [build|install|dmg]" >&2; exit 2 ;;
esac
xcodebuild -project macOS/GT-Zone.xcodeproj -scheme GT-Zone \
    -configuration Release -destination 'generic/platform=macOS' \
    -derivedDataPath "$PWD/build/macOS" build
app="$PWD/build/macOS/Build/Products/Release/GT-Zone.app"
echo "$app"
if [ "${1:-build}" = install ]; then
    xcrun swift tools/Install-macOS.swift "$app"
    open -a /Applications/GT-Zone.app --args --check-permissions
elif [ "${1:-build}" = dmg ]; then
    uv run --with dmgbuild==2.0.0 python tools/Build-DMG.py "$app"
fi
