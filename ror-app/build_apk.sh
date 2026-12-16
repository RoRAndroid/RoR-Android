#!/usr/bin/env bash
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
    -DROR_SRC="$ROR_SRC" -DSTAGE_INC="$WORK/inc" -DKEYWORD_CPP="$WORK/keyword_str.cpp"
  cmake --build "$WORK/build-$ABI" --parallel
  SO="$WORK/build-$ABI/libror_drive.so"
  [ -f "$SO" ] || die "libror_drive.so не собралась для $ABI"
  cp "$SO" "$WORK/stage/lib/$ABI/"
done

# 5. Упаковка + дефолтные звуки RoR в assets/sounds
mkdir -p "$WORK/assets/sounds"
cp "$ROR_SRC/resources/sounds/defaults.soundscript" "$WORK/assets/sounds/" 2>/dev/null || true
for f in "$ROR_SRC/resources/sounds"/default_*.wav; do
  bn="$(basename "$f")"
  case "$bn" in
    default_GPWS*|default_chatter*|default_AOA*|default_pistonprop*|default_turbojet*) continue ;;
    *) cp "$f" "$WORK/assets/sounds/" ;;
  esac
done
# Базовые меши, текстуры и материалы RoR (dirwheel.mesh, ror.material, flare.dds и др.)
mkdir -p "$WORK/assets/ror_res/materials" "$WORK/assets/ror_res/meshes" "$WORK/assets/ror_res/textures"
cp "$ROR_SRC/resources/materials/"*.material "$WORK/assets/ror_res/materials/" 2>/dev/null || true
cp "$ROR_SRC/resources/meshes/"*.mesh "$WORK/assets/ror_res/meshes/" 2>/dev/null || true
cp "$ROR_SRC/resources/meshes/"*.odef "$WORK/assets/ror_res/meshes/" 2>/dev/null || true
for f in "$ROR_SRC/resources/textures/"*; do
  bn="$(basename "$f")"
  case "$bn" in
    *.psd|*_bk.*|*_dn.*|*_fr.*|*_lf.*|*_rt.*|*_up.*|perlinvolume.dds|character.dds) continue ;;
    *) cp "$f" "$WORK/assets/ror_res/textures/" 2>/dev/null || true ;;
  esac
done
BT="$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -n 1)"
JAR="$(ls "$ANDROID_HOME"/platforms/android-*/android.jar | sort -V | tail -n 1)"
command -v javac >/dev/null || die "нет javac (нужен JDK для NetHelper.java)"
[ -x "$BT/d8" ] || die "нет d8 в $BT"
mkdir -p "$WORK/java" "$WORK/dex"
javac -Xlint:-options -source 1.8 -target 1.8 -classpath "$JAR" -d "$WORK/java" "$HERE/NetHelper.java"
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
    <uses-permission android:name="android.permission.MANAGE_EXTERNAL_STORAGE" />
    <application android:label="RoR Android" android:hasCode="true"
        android:extractNativeLibs="true" android:requestLegacyExternalStorage="true" android:usesCleartextTraffic="true">
        <activity android:name="android.app.NativeActivity" android:label="RoR Android"
            android:exported="true" android:screenOrientation="sensorLandscape"
            android:configChanges="orientation|screenSize|keyboardHidden|screenLayout|smallestScreenSize"
            android:theme="@android:style/Theme.Black.NoTitleBar.Fullscreen">
            <meta-data android:name="android.app.lib_name" android:value="ror_drive" />
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>
    </application>
</manifest>
XML
"$BT/aapt2" link -o "$WORK/base.apk" -I "$JAR" --manifest "$WORK/AndroidManifest.xml" -A "$WORK/assets" \
  --min-sdk-version "$API" --target-sdk-version "$TARGET_SDK" --version-code 1 --version-name 0.1
( cd "$WORK/stage" && zip -q -r "$WORK/base.apk" lib classes.dex )
"$BT/zipalign" -f -p 4 "$WORK/base.apk" "$WORK/aligned.apk"
keytool -genkeypair -keystore "$WORK/debug.keystore" -storepass android -keypass android \
  -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
  -dname "CN=Android Debug,O=Android,C=US" >/dev/null 2>&1
"$BT/apksigner" sign --ks "$WORK/debug.keystore" --ks-pass pass:android --key-pass pass:android \
  --out "$OUT_APK" "$WORK/aligned.apk"
"$BT/apksigner" verify "$OUT_APK"
echo "Готово: $OUT_APK ($(du -h "$OUT_APK" | cut -f1))"
