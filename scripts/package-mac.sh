#!/bin/sh
# Mikser – pack the Mac download (Mikser-Mac.zip) from the plugins built by build-mac.sh.
# Run on a Mac after:   sh scripts/build-mac.sh
# Then:                 sh scripts/package-mac.sh
# Result: dist/Mikser-Mac.zip  -> upload it to the server into /var/lib/mikser/downloads/
set -e
cd "$(dirname "$0")/.."
[ "$(uname)" = "Darwin" ] || { echo "Run this on a Mac."; exit 1; }
VERSION="$(sed -n 's/^project([A-Za-z]* VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
STAGE="build/mac-stage/Mikser-Mac"
rm -rf build/mac-stage; mkdir -p "$STAGE/VST3" "$STAGE/Components" dist
n=0
for t in Scrub ScrubPro Harun Smash Sog Samt Funke Dig Tap Platz Biss Echo Zwilling Glut Ton DeEss Verb Limit Shot Pinsel Eq Comp Multi Loud Harmony Rummelo; do
  # only bundles that were really built (CMake lays out an empty bundle for every plugin, also the ones a quick build skips)
  for b in build/${t}_artefacts/Release/VST3/Mikser\ *.vst3; do [ -f "$b/Contents/MacOS/$(basename "$b" .vst3)" ] && cp -R "$b" "$STAGE/VST3/" && n=$((n+1)); done
  for b in build/${t}_artefacts/Release/AU/Mikser\ *.component; do [ -f "$b/Contents/MacOS/$(basename "$b" .component)" ] && cp -R "$b" "$STAGE/Components/" && n=$((n+1)); done
done
[ "$n" -gt 0 ] || { echo "No built plugins found. Run scripts/build-mac.sh first."; exit 1; }
# sign ad hoc so Apple Silicon loads them; the installer signs again on the user's Mac
for b in "$STAGE"/VST3/*.vst3 "$STAGE"/Components/*.component; do codesign --force --deep --sign - "$b" >/dev/null 2>&1 || true; done
cp installers/mac/install.sh installers/mac/uninstall.sh "$STAGE/"
cat > "$STAGE/READ ME.txt" <<TXT
Mikser $VERSION by Avko – free plugins for vocals, mixing and beats.

Install: open Terminal, type "sh " (with the space), drag install.sh from this
folder into the window and press Enter. No password needed.

Remove: the same with uninstall.sh.

https://mikser.app
TXT
rm -f dist/Mikser-Mac.zip
ditto -c -k --keepParent "$STAGE" dist/Mikser-Mac.zip
echo "Done: dist/Mikser-Mac.zip (Mikser $VERSION, $n bundles)"
echo "Upload:  scp dist/Mikser-Mac.zip root@89.144.55.18:/var/lib/mikser/downloads/"
