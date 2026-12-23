#!/usr/bin/env bash
# This file is part of RoR Android (Android port of Rigs of Rods).
# Copyright 2025-2026 RoR Android Contributors
# Licensed under the GNU General Public License v3.0 or later (see COPYING).
# Сборка APK приложения RoR Android без Gradle и без OGRE:
# NDK собирает libror_drive.so, aapt2/zipalign/apksigner упаковывают APK.
# Нужны: ANDROID_NDK, ANDROID_HOME, ninja, zip, Java (keytool), заголовки libogre-1.12-dev,
# libfmt-dev, libois-dev, angelscript-dev из apt (используются только как заголовки).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(dirname "$HERE")"
: "${ANDROID_NDK:?Задайте ANDROID_NDK}"
: "${ANDROID_HOME:?Задайте ANDROID_HOME}"
ABIS="${ABIS:-${ABI:-arm64-v8a x86_64}}"
API="${API:-25}"
TARGET_SDK="${TARGET_SDK:-33}"
WORK="${WORK:-$ROOT/apk-work}"
OUT_APK="${OUT_APK:-$ROOT/ror-android.apk}"
ROR_SRC="${ROR_SRC:-$ROOT/ror-parser/rigs-of-rods}"
COMMIT_CNT="$(git -C "$ROOT" rev-list --count HEAD 2>/dev/null || echo 1)"
VER_CODE="${VER_CODE:-$((1000 + COMMIT_CNT))}"
VER_NAME="${VER_NAME:-0.${VER_CODE}}"
die() { echo "ОШИБКА: $*" >&2; exit 1; }

rm -rf "$WORK"; mkdir -p "$WORK/inc" "$WORK/stage/lib"

# 1. Исходники парсера RoR (нужна только папка source/main и external/header_only)
if [ ! -d "$ROR_SRC" ]; then
  git clone --depth 1 https://github.com/RigsOfRods/rigs-of-rods.git "$ROR_SRC"
fi
MAIN="$ROR_SRC/source/main"

# 2. Заголовки из apt: копируем в отдельную папку, чтобы не подмешивать системные /usr/include в сборку под Android
for d in OGRE OIS fmt; do
  [ -d "/usr/include/$d" ] || die "нет /usr/include/$d (установите libogre-1.12-dev libois-dev libfmt-dev)"
  ls -ld "/usr/include/$d"; cp -rL "/usr/include/$d" "$WORK/inc/"
done

[ -f /usr/include/angelscript.h ] || die "нет angelscript.h (angelscript-dev)"
cp /usr/include/angelscript.h "$WORK/inc/"

# 3. KeywordToString живёт в Application.cpp, который тянет весь игровой код — вынимаем только функцию
{
  echo '#include "Application.h"'
  echo 'namespace RigDef {'
  awk '/^const char \* KeywordToString/{p=1} p{print} p&&/^}/{exit}' "$MAIN/Application.cpp" | tr -d '\r'
  echo '}'
} > "$WORK/keyword_str.cpp"

# 4. Нативная библиотека (arm64-v8a для телефонов + x86_64 для WSA/эмуляторов)
for ABI in $ABIS; do
  mkdir -p "$WORK/stage/lib/$ABI"
  cmake -S "$HERE" -B "$WORK/build-$ABI" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="android-$API" -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release \
    -DROR_SRC="$ROR_SRC" -DSTAGE_INC="$WORK/inc" -DKEYWORD_CPP="$WORK/keyword_str.cpp" \
    -DAPP_VER_CODE="$VER_CODE" -DAPP_VER_NAME="$VER_NAME"
  cmake --build "$WORK/build-$ABI" --parallel
  SO="$WORK/build-$ABI/libror_drive.so"
  [ -f "$SO" ] || die "libror_drive.so не собралась для $ABI"
  cp "$SO" "$WORK/stage/lib/$ABI/"
done

# 5. Упаковка + дефолтные звуки RoR в assets/sounds
mkdir -p "$WORK/assets/sounds"
cp "$ROR_SRC/resources/sounds/defaults.soundscript" "$WORK/assets/sounds/" 2>/dev/null || true
for f in "$ROR_SRC/resources/sounds"/default_*.wav; do
  [ -f "$f" ] || continue
  bn="$(basename "$f")"
  case "$bn" in
    default_chatter*) continue ;;
    *) cp "$f" "$WORK/assets/sounds/" ;;
  esac
done
for mt in "$ROR_SRC/resources/sounds/main_menu_tune.wav" "$ROR_SRC/resources/main_menu_tune.wav"; do
  if [ -f "$mt" ]; then cp "$mt" "$WORK/assets/sounds/main_menu_tune.wav"; break; fi
done

mkdir -p "$WORK/assets/ror_res/materials" "$WORK/assets/ror_res/managed_materials" "$WORK/assets/ror_res/managed_materials/texture" "$WORK/assets/ror_res/meshes" "$WORK/assets/ror_res/textures" \
         "$WORK/assets/ror_res/wallpapers" "$WORK/assets/ror_res/dashboards" "$WORK/assets/ror_res/icons" \
         "$WORK/assets/ror_res/paged" "$WORK/assets/ror_res/config" "$WORK/assets/ror_res/fonts" "$WORK/assets/ror_res/airfoils"
cp "$ROR_SRC/resources/materials/"*.material "$WORK/assets/ror_res/materials/" 2>/dev/null || true
cp "$ROR_SRC/resources/managed_materials/"*.material "$WORK/assets/ror_res/managed_materials/" 2>/dev/null || true
cp "$ROR_SRC/resources/managed_materials/texture/"*.material "$WORK/assets/ror_res/managed_materials/texture/" 2>/dev/null || true
cp "$ROR_SRC/resources/meshes/"*.mesh "$WORK/assets/ror_res/meshes/" 2>/dev/null || true
cp "$ROR_SRC/resources/meshes/"*.skeleton "$WORK/assets/ror_res/meshes/" 2>/dev/null || true
cp "$ROR_SRC/resources/meshes/"*.odef "$WORK/assets/ror_res/meshes/" 2>/dev/null || true
for f in "$ROR_SRC/resources/textures/"*; do
  [ -f "$f" ] || continue
  bn="$(basename "$f")"
  case "$bn" in
    *.psd|*_bk.*|*_dn.*|*_fr.*|*_lf.*|*_rt.*|*_up.*|perlinvolume.dds) continue ;;
    *) cp "$f" "$WORK/assets/ror_res/textures/" 2>/dev/null || true ;;
  esac
done
for f in "$ROR_SRC/resources/wallpapers/"*.jpg "$ROR_SRC/resources/wallpapers/"*.png; do
  [ -f "$f" ] && cp "$f" "$WORK/assets/ror_res/wallpapers/" || true
done
for f in "$ROR_SRC/resources/dashboards/"*; do
  [ -f "$f" ] || continue
  case "$f" in *.psd) continue ;; *) cp "$f" "$WORK/assets/ror_res/dashboards/" ;; esac
done
for f in "$ROR_SRC/resources/icons/"*.png "$ROR_SRC/resources/icons/"*.imageset "$ROR_SRC/resources/icons/"*.xml; do
  [ -f "$f" ] && cp "$f" "$WORK/assets/ror_res/icons/" || true
done
for f in "$ROR_SRC/resources/paged/"*; do
  [ -f "$f" ] || continue
  case "$f" in *.psd) continue ;; *) cp "$f" "$WORK/assets/ror_res/paged/" ;; esac
done
for f in "$ROR_SRC/resources/airfoils/"*.afl; do
  [ -f "$f" ] && cp "$f" "$WORK/assets/ror_res/airfoils/" || true
done
for gmc in "$ROR_SRC/resources/skeleton/config/ground_models.cfg" "$ROR_SRC/resources/config/ground_models.cfg"; do
  if [ -f "$gmc" ]; then cp "$gmc" "$WORK/assets/ror_res/config/ground_models.cfg"; break; fi
done
FONT_TTF="$(find "$ROR_SRC/resources" -maxdepth 4 -iname 'DejaVuSans.ttf' -print -quit || true)"
if [ -z "$FONT_TTF" ] && [ -f /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf ]; then
  FONT_TTF="/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
fi
if [ -n "$FONT_TTF" ] && [ -f "$FONT_TTF" ]; then
  cp "$FONT_TTF" "$WORK/assets/ror_res/fonts/DejaVuSans.ttf"
fi
cp "$ROOT/COPYING" "$WORK/assets/ror_res/COPYING" 2>/dev/null || true
cp "$ROOT/AUTHORS.md" "$WORK/assets/ror_res/AUTHORS.md" 2>/dev/null || true
cp "$ROOT/THIRD_PARTY_NOTICES.md" "$WORK/assets/ror_res/THIRD_PARTY_NOTICES.md" 2>/dev/null || true
cat > "$WORK/assets/ror_res/SOURCE_OFFER.txt" <<'TXT'
RoR Android — Port of Rigs of Rods for Android
License: GNU General Public License v3.0 or later (see COPYING), NO WARRANTY.
Corresponding Source: https://github.com/RoRAndroid/RoR-Android (branch: wip-driving)
Upstream Rigs of Rods: https://github.com/RigsOfRods/rigs-of-rods
TXT
BT="$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -n 1)"
JAR="$(ls "$ANDROID_HOME"/platforms/android-*/android.jar | sort -V | tail -n 1)"
command -v javac >/dev/null || die "нет javac (нужен JDK для NetHelper.java)"
[ -x "$BT/d8" ] || die "нет d8 в $BT"
mkdir -p "$WORK/java" "$WORK/dex"
javac -Xlint:-options -source 1.8 -target 1.8 -classpath "$JAR" -d "$WORK/java" "$HERE/NetHelper.java" "$HERE/MainActivity.java" "$HERE/ApkProvider.java"
"$BT/d8" --min-api "$API" --lib "$JAR" --output "$WORK/dex" $(find "$WORK/java" -name '*.class')
[ -f "$WORK/dex/classes.dex" ] || die "classes.dex не собрался"
cp "$WORK/dex/classes.dex" "$WORK/stage/classes.dex"

cat > "$WORK/AndroidManifest.xml" <<'XML'
<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="org.rorandroid.drive">
    <uses-feature android:glEsVersion="0x00020000" android:required="true" />
    <uses-permission android:name="android.permission.INTERNET" />
    <uses-permission android:name="android.permission.READ_EXTERNAL_STORAGE" />
    <uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE" />
    <uses-permission android:name="android.permission.REQUEST_INSTALL_PACKAGES" />
    <application android:label="RoR Android" android:icon="@mipmap/ic_launcher" android:hasCode="true"
        android:extractNativeLibs="true" android:requestLegacyExternalStorage="true" android:usesCleartextTraffic="true">
        <activity android:name="org.rorandroid.drive.MainActivity" android:label="RoR Android"
            android:exported="true" android:screenOrientation="sensorLandscape"
            android:configChanges="orientation|screenSize|keyboardHidden|screenLayout|smallestScreenSize"
            android:theme="@android:style/Theme.Black.NoTitleBar.Fullscreen">
            <meta-data android:name="android.app.lib_name" android:value="ror_drive" />
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>
        <provider android:name="org.rorandroid.drive.ApkProvider"
            android:authorities="org.rorandroid.drive.apkprovider"
            android:exported="false" android:grantUriPermissions="true" />
    </application>
    <queries>
        <intent>
            <action android:name="android.intent.action.VIEW" />
            <data android:mimeType="application/vnd.android.package-archive" />
        </intent>
    </queries>
</manifest>
XML

# Иконка приложения из ресурсов оригинала RoR (или генерация логотипа в PNG)
mkdir -p "$WORK/res/mipmap-xxhdpi" "$WORK/res_flat"
python3 - "$ROR_SRC" "$WORK/res/mipmap-xxhdpi/ic_launcher.png" <<'ICO_PY'
import glob, os, shutil, struct, sys, zlib
ror_src, out_png = sys.argv[1], sys.argv[2]
picked = False
for pat in ("**/ror.png", "**/RoR.png", "**/ror_icon*.png", "**/appicon*.png", "**/logo*.png"):
    cands = [p for p in glob.glob(os.path.join(ror_src, pat), recursive=True) if os.path.isfile(p)]
    if cands:
        cands.sort(key=lambda x: os.path.getsize(x), reverse=True)
        shutil.copyfile(cands[0], out_png)
        print("Icon PNG from:", cands[0])
        picked = True
        break
if not picked:
    for pat in ("**/ror.ico", "**/RoR.ico", "**/*.ico"):
        cands = [p for p in glob.glob(os.path.join(ror_src, pat), recursive=True) if os.path.isfile(p)]
        for ico in cands:
            b = open(ico, "rb").read()
            # В .ico ищем встроенный PNG наибольшего размера
            best = b""
            pos = 0
            sig = b"\x89PNG\r\n\x1a\n"
            while True:
                i = b.find(sig, pos)
                if i < 0: break
                end = b.find(b"IEND", i)
                if end > i:
                    chunk = b[i:end+8]
                    if len(chunk) > len(best): best = chunk
                pos = i + 8
            if best:
                open(out_png, "wb").write(best)
                print("Icon PNG extracted from ICO:", ico)
                picked = True
                break
        if picked: break
if not picked:
    # Фоллбэк: генерируем чёткую иконку 128x128 в стиле RoR (синий щит + шестерёнка/колесо)
    S = 128
    raw = bytearray()
    import math
    for y in range(S):
        raw.append(0)
        for x in range(S):
            dx, dy = x - S*0.5, y - S*0.5
            r = math.hypot(dx, dy)
            ang = math.atan2(dy, dx)
            if r > 60: cr,cg,cb,ca = 0,0,0,0
            elif r > 55: cr,cg,cb,ca = 56,182,255,255
            elif 34 <= r <= 47 or (28 <= r < 34 and (int((ang+3.14159)*6/3.14159) % 2 == 0)):
                cr,cg,cb,ca = 235,240,245,255
            elif 14 <= r <= 20:
                cr,cg,cb,ca = 255,155,40,255
            else:
                cr,cg,cb,ca = 18,34,58,255
            raw.extend((cr,cg,cb,ca))
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", S, S, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")
    open(out_png, "wb").write(png)
    print("Icon PNG generated fallback")
ICO_PY
"$BT/aapt2" compile --dir "$WORK/res" -o "$WORK/res_flat"
"$BT/aapt2" link -o "$WORK/base.apk" "$WORK/res_flat/"*.flat -I "$JAR" --manifest "$WORK/AndroidManifest.xml" -A "$WORK/assets" \
  --min-sdk-version "$API" --target-sdk-version "$TARGET_SDK" --version-code "$VER_CODE" --version-name "$VER_NAME"
( cd "$WORK/stage" && zip -q -r "$WORK/base.apk" lib classes.dex )
"$BT/zipalign" -f -p 4 "$WORK/base.apk" "$WORK/aligned.apk"
KEYSTORE="${ROR_KEYSTORE:-$HOME/.ror-android-debug.keystore}"
if [ ! -f "$KEYSTORE" ]; then
  mkdir -p "$(dirname "$KEYSTORE")"
  keytool -genkeypair -keystore "$KEYSTORE" -storepass android -keypass android \
    -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=RoR Android,O=RoRAndroid,C=US" >/dev/null 2>&1
fi
"$BT/apksigner" sign --ks "$KEYSTORE" --ks-pass pass:android --key-pass pass:android \
  --out "$OUT_APK" "$WORK/aligned.apk"
"$BT/apksigner" verify "$OUT_APK"
echo "Готово: $OUT_APK v${VER_NAME} (code=$VER_CODE, $(du -h "$OUT_APK" | cut -f1))"
