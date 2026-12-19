# RoR Android (Rigs of Rods Port for Android)

Native Android port of **[Rigs of Rods](https://github.com/RigsOfRods/rigs-of-rods)** written in C++17 + OpenGL ES 2.0 + Android NDK (no OGRE/MyGUI runtime required).

> **Active development branch:** [`wip-driving`](https://github.com/RoRAndroid/RoR-Android/tree/wip-driving)

## License

RoR Android is free software: you can redistribute it and/or modify it under the terms of the **GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version**.

This program is distributed in the hope that it will be useful, **WITHOUT ANY WARRANTY**; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the [COPYING](COPYING) file for the full GNU GPL v3 license text.

- Original game & upstream source: https://github.com/RigsOfRods/rigs-of-rods
- Authors & contributors: [AUTHORS.md](AUTHORS.md)
- Third-party libraries & asset notices: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)

## Building from Source (Corresponding Source)

Requirements on Linux / WSL (Ubuntu):
- Android SDK (`API 25+`, `TARGET_SDK=33`, `aapt2`, `d8`, `zipalign`, `apksigner`) and Android NDK
- `ninja-build`, `cmake`, `zip`, `openjdk` (`javac`, `keytool`), `python3`
- Header-only dependencies from apt: `sudo apt install ninja-build zip libogre-1.12-dev libfmt-dev libois-dev angelscript-dev`

Build universal APK (`arm64-v8a`, `armeabi-v7a`, `x86_64`):
```bash
ANDROID_NDK=/path/to/ndk ANDROID_HOME=/path/to/android-sdk ABIS="arm64-v8a armeabi-v7a x86_64" bash ror-app/build_apk.sh
```
