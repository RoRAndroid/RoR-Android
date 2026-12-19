#!/usr/bin/env bash
# This file is part of RoR Android (Android port of Rigs of Rods).
# Copyright 2025-2026 RoR Android Contributors
# Licensed under the GNU General Public License v3.0 or later (see COPYING).
# Шаг 2: собрать OGRE Sample Browser под Android и упаковать в APK.
#
# OGRE 1.11 упаковывает APK через давно мёртвые `android update project` и
# `ant`. Поэтому нативную библиотеку и ассеты мы берём у OGRE, а сам APK
# собираем современными инструментами (aapt2, zipalign, apksigner).
#
# Требуется: ANDROID_NDK, ANDROID_HOME (на раннере GitHub есть оба), ninja,
# zip, Java (для keytool/apksigner).
#
# Опции CMake для OGRE те же, что в build_ogre_android.sh, плюс включены
# примеры (OGRE_BUILD_SAMPLES=ON).

set -euo pipefail

# CMake 4.x не читает проекты с cmake_minimum_required < 3.5 (OGRE 1.11 такой).
export CMAKE_POLICY_VERSION_MINIMUM=3.5

: "${ANDROID_NDK:?Задайте ANDROID_NDK}"
: "${ANDROID_HOME:?Задайте ANDROID_HOME (корень Android SDK)}"

ABI="arm64-v8a"                        # скрипт рассчитан только на arm64
API="${API:-24}"                       # minSdk
TARGET_SDK="${TARGET_SDK:-33}"         # targetSdk (Android 14+ не ставит приложения с targetSdk < 23)
OGRE_TAG="${OGRE_TAG:-v1.11.6}"
OGRE_SRC="${OGRE_SRC:-$PWD/ogre}"
BUILD_DIR="${BUILD_DIR:-$PWD/build-ogre-apk-$ABI}"
WORK_DIR="${WORK_DIR:-$PWD/apk-work}"
OUT_APK="${OUT_APK:-$PWD/ogre-sample-browser.apk}"

die() { echo "ОШИБКА: $*" >&2; exit 1; }

# --- 1. Исходники OGRE + исправление для zziplib ---------------------------
if [ ! -d "$OGRE_SRC" ]; then
  git clone --branch "$OGRE_TAG" --depth 1 \
    https://github.com/OGRECave/ogre.git "$OGRE_SRC"
fi

# zziplib (ветка develop) без этого не собирается: OGRE передаёт -DBASH=sh,
# а zziplib ищет "sh" в папке сборки. Тогда zziplib не ставится и ZIP
# выключается (сборка падает на OgreAPKZipArchive.cpp).
sed -i 's|-DBASH=sh|-DBASH=/bin/sh|' "$OGRE_SRC/CMake/Dependencies.cmake"

# Смещение курсора относительно касания: OGRE берёт координаты касания
# "сырыми" (относительно всего экрана), а рисует в окне приложения. Если окно
# сдвинуто (вырез камеры, системная панель), курсор уезжает. Берём координаты
# относительно окна.
sed -i 's/AMotionEvent_getRawX(event, 0)/AMotionEvent_getX(event, 0)/; s/AMotionEvent_getRawY(event, 0)/AMotionEvent_getY(event, 0)/' \
  "$OGRE_SRC/Components/Bites/src/OgreApplicationContext.cpp"

# --- 2. Сборка OGRE + Sample Browser ---------------------------------------
cmake -S "$OGRE_SRC" -B "$BUILD_DIR" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="$ABI" \
  -DANDROID_PLATFORM="android-$API" \
  -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release \
  -DOGRE_STATIC=ON \
  -DOGRE_BUILD_DEPENDENCIES=ON \
  -DOGRE_BUILD_RENDERSYSTEM_GLES2=ON \
  -DOGRE_BUILD_COMPONENT_BITES=ON \
  -DOGRE_BUILD_COMPONENT_OVERLAY=ON \
  -DOGRE_BUILD_COMPONENT_PAGING=ON \
  -DOGRE_BUILD_COMPONENT_TERRAIN=ON \
  -DOGRE_BUILD_COMPONENT_RTSHADERSYSTEM=ON \
  -DOGRE_BUILD_COMPONENT_MESHLODGENERATOR=ON \
  -DOGRE_BUILD_SAMPLES=ON \
  -DOGRE_INSTALL_SAMPLES=OFF \
  -DOGRE_BUILD_TOOLS=OFF \
  -DOGRE_BUILD_TESTS=OFF

# Второй проход конфигурации (как в build_ogre_android.sh, там он сработал).
cmake "$BUILD_DIR"

cmake --build "$BUILD_DIR" --target SampleBrowser --parallel

# --- 3. Что у нас получилось -----------------------------------------------
# Из-за современного NDK папка libs у OGRE может оказаться без подпапки ABI,
# поэтому ищем библиотеку по имени.
SO_FILE="$(find "$BUILD_DIR" -name libOgreSampleBrowser.so | head -n 1)"
[ -n "$SO_FILE" ] || die "libOgreSampleBrowser.so не найдена в $BUILD_DIR"
ASSETS_DIR="$BUILD_DIR/SampleBrowserNDK/assets"
[ -d "$ASSETS_DIR" ] || die "нет папки ассетов $ASSETS_DIR"
CXX_SHARED="$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
[ -f "$CXX_SHARED" ] || die "нет libc++_shared.so: $CXX_SHARED"

echo "Библиотека: $SO_FILE"
echo "Ассеты:     $ASSETS_DIR"

# --- 4. Инструменты Android SDK --------------------------------------------
BT_DIR="$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -n 1)"
ANDROID_JAR="$(ls "$ANDROID_HOME"/platforms/android-*/android.jar | sort -V | tail -n 1)"
for tool in aapt2 zipalign apksigner; do
  [ -e "$BT_DIR/$tool" ] || die "нет $tool в $BT_DIR"
done
echo "build-tools: $BT_DIR"
echo "android.jar: $ANDROID_JAR"

# --- 5. Манифест (свой: шаблон OGRE рассчитан на старый ant) --------------
rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR/stage/lib/$ABI"

cat > "$WORK_DIR/AndroidManifest.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="org.ogre.browser">

    <uses-feature android:glEsVersion="0x00020000" android:required="true" />

    <application
        android:label="OGRE Sample Browser"
        android:hasCode="false"
        android:extractNativeLibs="true">
        <activity
            android:name="android.app.NativeActivity"
            android:label="OGRE Sample Browser"
            android:exported="true"
            android:configChanges="orientation|screenSize|keyboardHidden"
            android:theme="@android:style/Theme.Black.NoTitleBar.Fullscreen">
            <meta-data android:name="android.app.lib_name"
                       android:value="OgreSampleBrowser" />
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>
    </application>
</manifest>
EOF

# --- 6. Упаковка ------------------------------------------------------------
"$BT_DIR/aapt2" link \
  -o "$WORK_DIR/base.apk" \
  -I "$ANDROID_JAR" \
  --manifest "$WORK_DIR/AndroidManifest.xml" \
  -A "$ASSETS_DIR" \
  --min-sdk-version "$API" \
  --target-sdk-version "$TARGET_SDK" \
  --version-code 1 \
  --version-name "$OGRE_TAG"

cp "$SO_FILE" "$WORK_DIR/stage/lib/$ABI/libOgreSampleBrowser.so"
cp "$CXX_SHARED" "$WORK_DIR/stage/lib/$ABI/libc++_shared.so"
( cd "$WORK_DIR/stage" && zip -q -r "$WORK_DIR/base.apk" lib )

"$BT_DIR/zipalign" -f -p 4 "$WORK_DIR/base.apk" "$WORK_DIR/aligned.apk"

# --- 7. Подпись отладочным ключом ------------------------------------------
keytool -genkeypair -keystore "$WORK_DIR/debug.keystore" \
  -storepass android -keypass android \
  -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
  -dname "CN=Android Debug,O=Android,C=US" >/dev/null 2>&1

"$BT_DIR/apksigner" sign \
  --ks "$WORK_DIR/debug.keystore" \
  --ks-pass pass:android --key-pass pass:android \
  --out "$OUT_APK" "$WORK_DIR/aligned.apk"

"$BT_DIR/apksigner" verify "$OUT_APK"

echo
echo "Готово: $OUT_APK ($(du -h "$OUT_APK" | cut -f1))"
