#!/usr/bin/env bash
# Build and sign a local standalone APK with the Android command-line tools.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-"$HOME/Android/Sdk"}}
ndk=${ANDROID_NDK_HOME:-"$sdk/ndk/28.2.13676358"}
tools="$sdk/build-tools/${ANDROID_BUILD_TOOLS:-36.0.0}"
platform="$sdk/platforms/android-33/android.jar"
out=${WORLDS_ANDROID_OUT:-"$root/build-android"}
mkdir -p "$out"
out=$(cd "$out" && pwd)
deps="$out/deps"
mkdir -p "$deps"

for path in "$ndk/build/cmake/android.toolchain.cmake" "$tools"/{aapt2,zipalign,apksigner} "$platform"; do
    [[ -f "$path" ]] || { echo "Missing $path. See android/README.md." >&2; exit 1; }
done
for tool in cmake ninja curl sha256sum tar unzip zip keytool java; do
    command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
done

fetch() {
    local file="$deps/$1" hash=$2 url=$3
    if [[ ! -f "$file" ]] || ! echo "$hash  $file" | sha256sum --check --status; then
        curl --fail --location --retry 3 --silent --show-error "$url" -o "$file.part"
        echo "$hash  $file.part" | sha256sum --check
        mv "$file.part" "$file"
    fi
}
fetch glm.tar.gz 9f3174561fd26904b23f0db5e560971cbf9b3cbda0b280f04d5c379d03bf234c \
    https://codeload.github.com/g-truc/glm/tar.gz/refs/tags/1.0.1
fetch openxr.aar a298c326085b09181c85235fb04d37510939bd30938ed4322c093c09780e8643 \
    https://repo.maven.apache.org/maven2/org/khronos/openxr/openxr_loader_for_android/1.1.65/openxr_loader_for_android-1.1.65.aar
tar -xzf "$deps/glm.tar.gz" -C "$deps" glm-1.0.1/glm glm-1.0.1/copying.txt
unzip -qo "$deps/openxr.aar" -d "$deps/openxr"

cmake -S "$root" -B "$out/native" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 \
    -DANDROID_STL=c++_static -DWORLDS_DEPS="$deps" -DBUILD_TESTING=OFF
cmake --build "$out/native" --target worlds

# Create the package from scratch so a deleted library cannot survive a rebuild.
tmp=$(mktemp -d "$out/package.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
cd "$tmp"
mkdir -p lib/arm64-v8a licenses
"$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-unneeded \
    "$out/native/libworlds.so" -o lib/arm64-v8a/libworlds.so
cp "$deps/openxr/jni/arm64-v8a/libopenxr_loader.so" lib/arm64-v8a/
cp "$deps/glm-1.0.1/copying.txt" licenses/glm.txt
cp "$deps/openxr/META-INF/LICENSE" licenses/openxr.txt
cp "$ndk/sources/android/native_app_glue/NOTICE" licenses/native-app-glue.txt
cp "$root/licenses/sgsr.txt" licenses/
"$tools/aapt2" compile --dir "$root/android/res" -o resources.zip
"$tools/aapt2" link -I "$platform" --manifest "$root/android/AndroidManifest.xml" \
    --debug-mode -o base.apk resources.zip
zip -q -0 base.apk lib/arm64-v8a/*.so licenses/*.txt
"$tools/zipalign" -P 16 4 base.apk aligned.apk

# Keep a dedicated development key outside the checkout for adb install -r.
keystore="$HOME/.android/oneiric-meridian-debug.keystore"
if [[ ! -f "$keystore" ]]; then
    (umask 077
     mkdir -p "$(dirname "$keystore")"
     keytool -genkeypair -keystore "$keystore" -alias androiddebugkey -keyalg RSA \
        -keysize 2048 -validity 10000 -storepass android -keypass android \
        -dname "CN=Android Debug,O=Oneiric Meridian,C=XX" -noprompt)
fi
apk="$out/oneiric-meridian-debug.apk"
"$tools/apksigner" sign --ks "$keystore" --ks-key-alias androiddebugkey \
    --ks-pass pass:android --key-pass pass:android --v4-signing-enabled false --out "$apk" aligned.apk
"$tools/zipalign" -c -P 16 4 "$apk"
"$tools/apksigner" verify "$apk"
echo "Verified $apk"
