# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# Build a Jane's F/A-18 1.01F tree without running a Windows installer.
#
# The disc zip contains an Alcohol 120% MDF (Mode 1, 2352-byte sectors).
# The sim itself is ordinary directories on that disc. Mission, Training
# and Resource are the only groups packed in the InstallShield cabinet
# data1.cab, which unshield extracts. The 1.01F update is a WinZip
# self-extractor, so unzip overlays it. SafeDisc 1.35 does not run under
# Wine; the no-CD F18.exe shipped in the patch archive replaces the stub.
set -eu
set -o pipefail

: "${discZip:?}"
: "${patchZip:?}"
: "${mdf2iso:?}"
: "${out:?}"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"

echo "extracting the disc image"
python3 - "$discZip" "$work/zip" << 'PY'
import os, sys, zipfile
zip_path, dest = sys.argv[1], sys.argv[2]
os.makedirs(dest, exist_ok=True)
z = zipfile.ZipFile(zip_path)
mdfs = [n for n in z.namelist() if n.lower().endswith(".mdf")]
if len(mdfs) != 1:
    raise SystemExit(f"expected one .mdf in the disc zip, found {mdfs}")
z.extract(mdfs[0], dest)
with open(os.path.join(dest, "mdf-path"), "w", encoding="utf-8") as fh:
    fh.write(os.path.join(dest, mdfs[0]))
PY
mdf=$(cat "$work/zip/mdf-path")

echo "converting Mode 1 sectors"
python3 "$mdf2iso" "$mdf" "$work/image.iso"
rm -f "$mdf"

echo "extracting the disc filesystem"
set +e
7z x -y -bd "-o$work/iso" "$work/image.iso"
status=$?
set -e
if [ "$status" -gt 1 ]; then
  echo "7z failed with status $status" >&2
  exit "$status"
fi
rm -f "$work/image.iso"
cdroot=$(find "$work/iso" -type f -iname 'data1.cab' -printf '%h\n' -quit)
if [ -z "$cdroot" ]; then
  echo "data1.cab is not on the disc image" >&2
  exit 1
fi
echo "disc root $cdroot"

copy_tree() {
  src=$(find "$cdroot" -mindepth 1 -maxdepth 1 -type d -iname "$1" -print -quit)
  if [ -z "$src" ]; then
    echo "disc is missing $1/" >&2
    exit 1
  fi
  cp -a "$src" "$out/"
}

copy_file() {
  src=$(find "$cdroot" -mindepth 1 -maxdepth 1 -type f -iname "$1" -print -quit)
  if [ -z "$src" ]; then
    echo "disc is missing $1" >&2
    exit 1
  fi
  cp -a "$src" "$out/"
}

for name in Campaign Cockpits Data Joystick Lng Movies Ncape Sound Wrapper; do
  copy_tree "$name"
done
for name in \
  SKUNKCMP.DLL SKUNKCTL.DLL SKUNKFF.DLL SKUNKNET.DLL SKUNKSND.DLL \
  SKUNKUTL.DLL SKUNKVID.DLL WRAPPER.DLL UV.DLL SMACKW32.DLL MSS32.DLL \
  MSAPI.DLL MFC42.DLL MSVCRT.DLL DPLAYERX.DLL DRVMGT.DLL IFORCE2.DLL \
  F18KEYS.INI F18KEYSG.INI CREDITS.CMP
do
  copy_file "$name"
done

echo "extracting the InstallShield cabinet"
cab=$(find "$cdroot" -mindepth 1 -maxdepth 1 -type f -iname 'data1.cab' -print -quit)
unshield -d "$out" x "$cab"
rm -rf "$work/iso"

echo "applying the 1.01F patch"
python3 - "$patchZip" "$work/patchzip" << 'PY'
import os, sys, zipfile
zip_path, dest = sys.argv[1], sys.argv[2]
os.makedirs(dest, exist_ok=True)
z = zipfile.ZipFile(zip_path)
names = z.namelist()

def one(pred, label):
    hits = [n for n in names if pred(n)]
    if not hits:
        raise SystemExit(f"patch zip has no {label}")
    hits.sort(key=len)
    z.extract(hits[0], dest)
    return os.path.join(dest, hits[0])

upd = one(lambda n: n.lower().endswith("f18upd01.exe"), "f18upd01.exe")
nocd = one(
    lambda n: "crack" in n.lower() and n.lower().endswith("f18.exe"),
    "no-CD F18.exe",
)
with open(os.path.join(dest, "picked"), "w", encoding="utf-8") as fh:
    fh.write(upd + "\n" + nocd + "\n")
PY
upd=$(sed -n '1p' "$work/patchzip/picked")
nocd=$(sed -n '2p' "$work/patchzip/picked")
unzip -q -o "$upd" -d "$work/patched"

overlay_file() {
  base=$(basename "$1")
  target=$(find "$2" -mindepth 1 -maxdepth 1 -type f -iname "$base" -print -quit)
  if [ -n "$target" ]; then
    cp -a "$1" "$target"
  else
    cp -a "$1" "$2/$base"
  fi
}

data_dir=$(find "$out" -mindepth 1 -maxdepth 1 -type d -iname 'data' -print -quit)
objects_dir=$(find "$out" -mindepth 2 -maxdepth 3 -type d -iname 'objects' -print -quit)
if [ -z "$data_dir" ] || [ -z "$objects_dir" ]; then
  echo "install tree is missing Data/ or Ncape/OBJECTS/" >&2
  exit 1
fi

shopt -s nullglob
for f in "$work/patched"/DATA/*.DAT "$work/patched"/data/*.dat; do
  overlay_file "$f" "$data_dir"
done
for f in "$work/patched"/NCAPE/OBJECTS/*.3DG "$work/patched"/Ncape/OBJECTS/*.3dg; do
  overlay_file "$f" "$objects_dir"
done
shopt -u nullglob

for name in SKUNKNET.DLL WRAPPER.DLL SKUNKSND.DLL DPLAYERX.DLL DRVMGT.DLL; do
  src=$(find "$work/patched" -mindepth 1 -maxdepth 1 -type f -iname "$name" -print -quit)
  if [ -z "$src" ]; then
    echo "patch is missing $name" >&2
    exit 1
  fi
  overlay_file "$src" "$out"
done

# The patch also carries the SafeDisc stub (F18.EXE, 249119 bytes) and the
# still-protected F18.ICD. The no-CD executable is the one Wine can start.
cp -a "$nocd" "$out/F18.exe"
find "$out" -mindepth 1 -maxdepth 1 -type f -iname 'f18.exe' ! -name 'F18.exe' -delete
find "$out" -type f \( \
  -iname 'secdrv.sys' -o -iname 'clokspl.exe' -o -iname 'clcd16.dll' -o \
  -iname 'clcd32.dll' -o -iname '00000001.tmp' -o -iname 'makecat.exe' \
  \) -delete

if ! cmp -s "$nocd" "$out/F18.exe"; then
  echo "F18.exe is not the no-CD executable" >&2
  exit 1
fi
fn=$(find "$data_dir" -maxdepth 1 -type f -iname 'fnloaddb.dat' -print -quit)
patched_fn=$(find "$work/patched" -type f -iname 'fnloaddb.dat' -print -quit)
if ! cmp -s "$patched_fn" "$fn"; then
  echo "FNLOADDB.DAT was not replaced by the 1.01F patch" >&2
  exit 1
fi
obj=$(find "$objects_dir" -maxdepth 1 -type f -iname 'f18ed.3dg' -print -quit)
if [ -z "$obj" ]; then
  echo "patched F18ED.3DG did not land in the object directory" >&2
  exit 1
fi
if [ -z "$(find "$out/Mission" -name '*.cmf' -print -quit)" ]; then
  echo "Mission/*.cmf did not come out of data1.cab" >&2
  exit 1
fi
test -d "$out/Training"
test -d "$out/Resource"

count=$(find "$out" -type f | wc -l)
echo "$count files installed"
if [ "$count" -lt 500 ]; then
  echo "install tree looks incomplete ($count files)" >&2
  exit 1
fi
