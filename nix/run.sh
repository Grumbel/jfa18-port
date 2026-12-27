# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# Copy the assembled tree into a writable Wine prefix and start it.
# The Nix store is read-only, and the sim writes logs and saves beside itself.
#
# The prefix is only this game's. Inherited Wine settings are dropped so a
# WINEPREFIX already pointing at ~/.wine cannot pull this process into it.
# The sim asks the display for its own mode; explorer's virtual desktop
# keeps that inside a window instead of changing the host resolution.
# Gamescope scales that window. The desktop size is the nested screen.

: "${FA18_DATA:?}"
: "${FA18_DDRAW:?}"
: "${FA18_REG:?}"

if [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
  echo "jane-fa18: no DISPLAY or WAYLAND_DISPLAY is set" >&2
  exit 1
fi

unset WINEPREFIX WINEARCH WINEDLLOVERRIDES WINEDEBUG WINELOADER WINESERVER \
  WINEDLLPATH WINEESYNC WINEFSYNC WINE_LARGE_ADDRESS_AWARE
# With this set, explorer does not look for F18.exe in the current directory.
unset NoDefaultCurrentDirectoryInExePath
prefix="${HOME}/.local/share/jane-fa18"
export WINEPREFIX="$prefix/prefix"
export WINEARCH=win64
export WINEDEBUG="${FA18_WINEDEBUG:--all}"
# Skip the Mono/Gecko install prompts. Do not keep overrides from the caller.
# ddraw is the patched copy beside F18.exe: the menus attach a clipper before
# giving it a window, and stock Wine then draws behind that white window.
export WINEDLLOVERRIDES="mscoree,mshtml=;ddraw=n,b"
# Menus are 640x480. 1024x768 leaves room for the sim. Gamescope uses this
# as the nested screen and scales the window the game actually opens.
desktop="${FA18_DESKTOP:-1024x768}"
desktop_w="${desktop%x*}"
desktop_h="${desktop#*x}"
case "$desktop_w" in
  ''|*[!0-9]*) desktop_w="" ;;
esac
case "$desktop_h" in
  ''|*[!0-9]*) desktop_h="" ;;
esac
if [ -z "$desktop_w" ] || [ -z "$desktop_h" ] || [ "$desktop" != "${desktop_w}x${desktop_h}" ]; then
  echo "jane-fa18: FA18_DESKTOP must look like 1024x768, got '$desktop'" >&2
  exit 1
fi

# Without Gamescope the window is one host pixel per game pixel.
# FA18_GAMESCOPE=0 leaves it that way. The scaler fits the 4:3 mode in
# the output; nearest keeps the pixels sharp. FA18_GAMESCOPE_OUTPUT
# (for example 1920x1440) asks for a window of that size. Unset is
# fullscreen, and the output size then follows the monitor.
case "${FA18_GAMESCOPE:-1}" in
  0|no|false) use_gamescope=0 ;;
  1|yes|true) use_gamescope=1 ;;
  *)
    echo "jane-fa18: FA18_GAMESCOPE must be 0 or 1, got '${FA18_GAMESCOPE}'" >&2
    exit 1
    ;;
esac
filter="${FA18_GAMESCOPE_FILTER:-nearest}"
scaler="${FA18_GAMESCOPE_SCALER:-fit}"
output="${FA18_GAMESCOPE_OUTPUT:-}"
if [ "$use_gamescope" -eq 1 ]; then
  case "$filter" in
    linear|nearest|fsr|nis|pixel|sgsr) ;;
    *)
      echo "jane-fa18: FA18_GAMESCOPE_FILTER must be linear, nearest, fsr, nis, pixel, or sgsr, got '$filter'" >&2
      exit 1
      ;;
  esac
  case "$scaler" in
    auto|integer|fit|fill|stretch) ;;
    *)
      echo "jane-fa18: FA18_GAMESCOPE_SCALER must be auto, integer, fit, fill, or stretch, got '$scaler'" >&2
      exit 1
      ;;
  esac
  if [ -n "$output" ]; then
    output_w="${output%x*}"
    output_h="${output#*x}"
    case "$output_w" in
      ''|*[!0-9]*) output_w="" ;;
    esac
    case "$output_h" in
      ''|*[!0-9]*) output_h="" ;;
    esac
    if [ -z "$output_w" ] || [ -z "$output_h" ] || [ "$output" != "${output_w}x${output_h}" ]; then
      echo "jane-fa18: FA18_GAMESCOPE_OUTPUT must look like 1920x1440, got '$output'" >&2
      exit 1
    fi
  fi
fi

libpath=""
for d in /run/opengl-driver/lib /run/opengl-driver-32/lib; do
  if [ -d "$d" ]; then
    libpath="${libpath:+$libpath:}$d"
  fi
done
if [ -n "$libpath" ]; then
  export LD_LIBRARY_PATH="${libpath}${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi

mkdir -p "$prefix"
game="$WINEPREFIX/drive_c/FA-18"
marker="$prefix/source"

if [ ! -e "$WINEPREFIX/system.reg" ]; then
  echo "jane-fa18: creating a private prefix at $WINEPREFIX"
  wineboot -u
  wineserver -w
fi

if [ "$(cat "$marker" 2>/dev/null || true)" != "$FA18_DATA" ]; then
  echo "jane-fa18: copying the game to $game"
  stage=$(mktemp -d "$prefix/stage.XXXXXX")
  cp -a "$FA18_DATA/." "$stage/"
  chmod -R u+w "$stage"
  rm -rf "$game"
  mkdir -p "$WINEPREFIX/drive_c"
  mv "$stage" "$game"
  printf '%s\n' "$FA18_DATA" > "$marker"
fi

install -m644 "$FA18_DDRAW" "$game/ddraw.dll"

# Re-applied on every launch. An existing prefix otherwise keeps the paths
# from the first import, including a wrong textures directory.
echo "jane-fa18: writing registry paths"
wine regedit /s "$FA18_REG"
wineserver -w

# Re-applied on every launch. The game then resizes this desktop to the
# mode it picks.
display_reg="$prefix/display.reg"
cat > "$display_reg" << EOF
REGEDIT4

[HKEY_CURRENT_USER\\Software\\Wine\\Direct3D]
"VideoMemorySize"="512"

[HKEY_CURRENT_USER\\Software\\Wine\\Explorer]
"Desktop"="${desktop}"
EOF
wine regedit /s "$display_reg"
wineserver -w

cd "$game" || exit 1

# The Nix store copy is read-only. Pilots, squadron careers, and logs are
# written under the game directory inside this prefix.
note() {
  printf 'jane-fa18: %-9s %s\n' "$1" "$2"
}
note prefix "$WINEPREFIX"
note game "$game"
note pilots "$game/Resource/PILOTS"
note squadrons "$game/Resource/SQUADRON"
note log "$game/Resource/f18dev.log"
note window "$desktop"
if [ "$use_gamescope" -eq 1 ]; then
  if [ -n "$output" ]; then
    note scale "${scaler}/${filter}, window ${output}"
  else
    note scale "${scaler}/${filter}, fullscreen"
  fi
  note keys "Super+F fullscreen, Super+G grab keyboard, Super+N nearest, Super+B bilinear"
else
  note scale "off"
fi
note sim "P pause, G gear, F1 cockpit, F8 chase, Alt+S screenshot"

# The sim's timing loop misbehaves when it is scheduled across cores.
# Gamescope stays off that pin so scaling is not stuck behind the sim.
launch=(taskset -c 0 wine explorer "/desktop=fa18,${desktop}" F18.exe "$@")

if [ "$use_gamescope" -eq 1 ]; then
  gs=(gamescope -w "$desktop_w" -h "$desktop_h" -F "$filter" -S "$scaler")
  if [ -n "$output" ]; then
    gs+=(-W "$output_w" -H "$output_h")
  else
    gs+=(-f)
  fi
  # errexit would skip wineserver -w when the sim exits non-zero.
  status=0
  "${gs[@]}" -- "${launch[@]}" || status=$?
else
  status=0
  "${launch[@]}" || status=$?
fi
wineserver -w || true
exit "$status"
