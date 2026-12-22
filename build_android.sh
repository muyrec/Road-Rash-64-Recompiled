#!/bin/bash
# Builds the Android app: out/RR64-Recompiled-Android.apk (arm64 phones and tablets).
# Needs: the generated game code (tools/generate.sh your-rom.z64), a JDK, CMake + Ninja,
# and an Android SDK with build-tools, platform 34 and NDK r27.
#   ANDROID_SDK_ROOT=/path/to/sdk ./build_android.sh
set -euo pipefail
cd "$(dirname "$0")"
SDK="${ANDROID_SDK_ROOT:?Set ANDROID_SDK_ROOT to your Android SDK folder}"
BT=$(ls -d "$SDK"/build-tools/* | tail -1); JAR="$SDK/platforms/android-34/android.jar"; NDK=$(ls -d "$SDK"/ndk/* | tail -1)
[ -f RecompiledFuncs/lookup.cpp ] || { echo "Run tools/generate.sh with your ROM first."; exit 1; }

# 1. host tools (file_to_c) come from a desktop build of RT64
HOST=build-host; [ -x $HOST/file_to_c ] || { cmake -S lib/rt64/src/tools/file_to_c -B $HOST -G Ninja >/dev/null && ninja -C $HOST >/dev/null; }

# 2. native code
B=build-android
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static -DRT64_HOST_FILE_TO_C="$PWD/$HOST/file_to_c" >/dev/null
ninja -C $B

# 3. APK
W=out/android; rm -rf $W; mkdir -p $W/{gen,classes,dex,stage/lib/arm64-v8a}
LL="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
"$LL/llvm-strip" -o $W/stage/lib/arm64-v8a/libmain.so $B/libmain.so
"$LL/llvm-strip" -o $W/stage/lib/arm64-v8a/libSDL2.so $(find $B/SDL2 -name 'libSDL2.so' | head -1)
"$BT/aapt2" compile --dir android/res -o $W/res.zip
"$BT/aapt2" link -I "$JAR" --manifest android/AndroidManifest.xml -o $W/app.apk --java $W/gen $W/res.zip --auto-add-overlay
{ find android/src $W/gen -name '*.java'; find lib/SDL2/android-project/app/src/main/java -name '*.java'; } > $W/src.txt
javac -nowarn --release 11 -cp "$JAR" -d $W/classes @$W/src.txt 2> $W/javac.log || { cat $W/javac.log; exit 1; }
"$BT/d8" --release --min-api 26 --lib "$JAR" --output $W/dex $(find $W/classes -name '*.class'); cp $W/dex/classes.dex $W/stage/
(cd $W/stage && zip -q ../app.apk classes.dex && zip -q -0 -r ../app.apk lib)
"$BT/zipalign" -f -P 16 4 $W/app.apk $W/aligned.apk
# Your signing key, made on the first build. Keep it: updates only install over an app signed with the same key.
KS="${RR64_KEYSTORE:-release.keystore}"; PW="${RR64_KEYPASS:-rr64recomp}"
[ -f "$KS" ] || keytool -genkeypair -keystore "$KS" -storepass "$PW" -keypass "$PW" -alias rr64 -dname "CN=Muyrec" -keyalg RSA -keysize 2048 -validity 10000 2>/dev/null
"$BT/apksigner" sign --ks "$KS" --ks-pass "pass:$PW" --out out/RR64-Recompiled-Android.apk $W/aligned.apk
"$BT/apksigner" verify out/RR64-Recompiled-Android.apk && ls -l out/RR64-Recompiled-Android.apk
