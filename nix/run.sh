# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# Copy the assembled tree into a writable Wine prefix and start it.
# The Nix store is read-only, and the sim writes logs and saves beside itself.
#
# The prefix is only this game's. Inherited Wine settings are dropped so a
# WINEPREFIX already pointing at ~/.wine cannot pull this process into it.
# The sim asks the display for its own mode; explorer's virtual desktop
# keeps that inside a window instead of changing the host resolution.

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
# Menus are 640x480. 1024x768 leaves room for the sim without filling the host.
desktop="${FA18_DESKTOP:-1024x768}"
case "$desktop" in
  *x*) ;;
  *)
    echo "jane-fa18: FA18_DESKTOP must look like 1024x768, got '$desktop'" >&2
    exit 1
    ;;
esac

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
echo "jane-fa18: prefix $WINEPREFIX"
echo "jane-fa18: window ${desktop}"
# The sim's timing loop misbehaves when it is scheduled across cores.
taskset -c 0 wine explorer "/desktop=fa18,${desktop}" F18.exe "$@"
status=$?
wineserver -w || true
exit "$status"
