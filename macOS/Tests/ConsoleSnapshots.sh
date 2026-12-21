#!/bin/bash
# Run from the repository after building Debug into build/macOS.
set -eu
cd "$(dirname "$0")/../.."
app="$PWD/build/macOS/Build/Products/Debug/GT-Zone.app"
folder="$PWD/build/控制台截图"
request="$folder/window.txt"
mkdir -p "$folder"
rm -f "$request"
GT_CONSOLE_SNAPSHOTS="$folder" "$app/Contents/MacOS/GT-Zone" &
pid=$!
count=0
while kill -0 "$pid" 2>/dev/null; do
    if [[ -f "$request" ]]; then
        number=$(head -1 "$request")
        image=$(tail -1 "$request")
        [[ "$number" =~ ^[0-9]+$ && "$image" == "$folder/"*.png ]]
        screencapture -x -o -l"$number" "$image"
        count=$((count + 1))
        rm -f "$request"
    fi
    sleep 0.06
done
wait "$pid"
echo "$count captures in $folder"
[[ "$count" == 28 ]]
