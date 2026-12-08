#!/bin/sh
# Mikser by Avko – remove all Mikser plugins from this Mac.
#   curl -fsSL https://mikser.app/mac-uninstall | sh      (or: sh uninstall.sh)
set -e
for base in "$HOME/Library/Audio/Plug-Ins" "/Library/Audio/Plug-Ins"; do
  for p in "$base"/VST3/Mikser\ *.vst3 "$base"/Components/Mikser\ *.component; do
    [ -e "$p" ] || continue
    if [ -w "$(dirname "$p")" ]; then rm -rf "$p"; else sudo rm -rf "$p"; fi
    echo "removed $(basename "$p")"
  done
done
killall -9 AudioComponentRegistrar 2>/dev/null || true
echo "Mikser is removed. Restart your DAW."
