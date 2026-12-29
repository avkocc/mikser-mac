#!/bin/sh
# ---------------------------------------------------------------------------
#  Mikser by Avko – Mac installer (VST3 + AU, Intel and Apple Silicon)
#
#  Easiest: open Terminal and paste
#      curl -fsSL https://mikser.app/mac | sh
#
#  Or from the downloaded zip: unzip Mikser-Mac.zip, open Terminal, type "sh "
#  (with the space), drag install.sh from the Mikser-Mac folder in, press Enter.
#
#  Installs into your own Library (no admin password). Mikser is free and not
#  signed with an Apple developer account, so the script removes the download
#  quarantine flag and signs the plugins locally (ad hoc). That is all a DAW needs.
#
#  Options:  MIKSER_SYSTEM=1  install for all users (/Library, asks for your password)
#  Remove:   curl -fsSL https://mikser.app/mac-uninstall | sh
# ---------------------------------------------------------------------------
set -e
BASE="${MIKSER_BASE:-https://mikser.app}"

P='\033[1;35m'; W='\033[1;37m'; G='\033[0;90m'; R='\033[0;31m'; N='\033[0m'
say() { printf "%b\n" "$1"; }
die() { say "${R}✗ $1${N}"; exit 1; }

say ""
say "  ${W}Mikser${N} ${G}by Avko${N}"
say ""
[ "$(uname)" = "Darwin" ] || die "This installer is for macOS. Windows: download the setup from $BASE/download"

if [ "${MIKSER_SYSTEM:-0}" = "1" ]; then
  VST3_DIR="/Library/Audio/Plug-Ins/VST3"; AU_DIR="/Library/Audio/Plug-Ins/Components"; SUDO="sudo"
else
  VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"; AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"; SUDO=""
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# local mode: this script sits in the unzipped Mikser-Mac folder
SRC=""
case "$0" in
  *install.sh)
    HERE="$(cd "$(dirname "$0")" && pwd)"
    if find "$HERE" -maxdepth 2 -name "Mikser *.vst3" -type d | grep -q .; then SRC="$HERE"; fi ;;
esac
if [ -n "$SRC" ]; then
  say "${G}→ installing from $SRC${N}"
else
  command -v curl >/dev/null || die "curl not found"
  say "${G}→ downloading Mikser …${N}"
  curl -fSL --progress-bar "$BASE/download/Mikser-Mac.zip" -o "$TMP/mikser.zip" || die "download failed. Is $BASE reachable?"
  ditto -x -k "$TMP/mikser.zip" "$TMP/x" 2>/dev/null || unzip -q "$TMP/mikser.zip" -d "$TMP/x" || die "could not unpack the download"
  SRC="$TMP/x"
fi

$SUDO mkdir -p "$VST3_DIR" "$AU_DIR"

# older names of the same plugins (Fatboard, then FB …): remove so nothing shows up twice
for o in "Scrub" "Scrub Pro" "Harun" "Smash" "Sog" "Samt" "Funke" "Dig" "Tap" "Platz" "Biss" "Echo" "Zwilling" "Glut" "Ton" \
         "FB Clean" "FB Clean Pro" "FB Stack" "FB Drum Bus" "FB Swell" "FB Smooth Comp" "FB Ideas" "FB Sampler" "FB Finger Drums" \
         "FB Duck" "FB Fast Comp" "FB Delay" "FB Double" "FB Drive" "FB Tune" "FB De-Ess" "FB Reverb" "FB Limit" "FB One-Shot" \
         "Mikser Paint"; do          # Paint went into Swell in 0.19
  $SUDO rm -rf "$VST3_DIR/$o.vst3" "$AU_DIR/$o.component"
done

fix() {
  $SUDO xattr -dr com.apple.quarantine "$1" 2>/dev/null || true
  if command -v codesign >/dev/null 2>&1; then $SUDO codesign --force --deep --sign - "$1" >/dev/null 2>&1 || true; fi
}
put() {   # put <bundle> <dest dir> <label>
  name="$(basename "$1")"
  $SUDO rm -rf "$2/$name"
  $SUDO cp -R "$1" "$2/"
  fix "$2/$name"
  say "  ${P}✓${N} $3  $name"
}

n=0
find "$SRC" -maxdepth 4 -type d \( -name "*.vst3" -o -name "*.component" \) -prune > "$TMP/list"
while IFS= read -r p; do
  case "$p" in
    *.vst3)      put "$p" "$VST3_DIR" "VST3" ;;
    *.component) put "$p" "$AU_DIR" "AU  " ;;
  esac
  n=$((n+1))
done < "$TMP/list"
[ "$n" -gt 0 ] || die "no plugins found in the download"

killall -9 AudioComponentRegistrar 2>/dev/null || true   # Logic / GarageBand rescan Audio Units

say ""
say "${W}Done.${N} Restart your DAW and rescan plugins."
say "${G}FL Studio: Options > Manage plugins > Find installed plugins${N}"
say "${G}VST3 → $VST3_DIR${N}"
say "${G}AU   → $AU_DIR${N}"
say ""
