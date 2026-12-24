#!/usr/bin/env bash
# Run the standalone Vulkan benchmark over USB, without starting OpenXR.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
build=${WORLDS_ANDROID_OUT:-"$root/build-android"}/native
if [[ ! -f "$build/CMakeCache.txt" ]]; then
    echo "Run android/build.sh once to prepare the Android build." >&2
    exit 1
fi

# adb shell joins arguments into a command. Keep local paths on the host
# and only forward the benchmark's simple option names, IDs and numbers.
args=()
csv=
capture=
while (( $# )); do
    case "$1" in
        --csv) csv=${2:?Missing local CSV path}; shift ;;
        --capture) capture=${2:?Missing local capture directory}; shift ;;
        --help)
            echo "android/bench.sh --csv FILE [--world ID] [--view N] [--frames N] [--size SIDE]"
            echo "  [--scale 0.5..1] [--pico4] [--gsr] [--foveated] [--multiview] [--motion|--walk] [--vary-scale] [--capture DIR]"
            echo "  [--synthesis] [--taau] [--stability still|turn|pitch|sway|scale] [--no-taa]"
            exit 0 ;;
        *)
            [[ "$1" =~ ^[a-zA-Z0-9._-]+$ ]] || { echo "Invalid benchmark argument" >&2; exit 1; }
            args+=("$1") ;;
    esac
    shift
done
[[ -n "$csv" ]] || { echo "Specify --csv FILE. See --help." >&2; exit 1; }
mkdir -p -- "$(dirname -- "$csv")"
if [[ -n "$capture" ]]; then
    mkdir -p -- "$capture"
    args+=(--capture eyes)
fi
cmake --build "$build" --target bench_stereo
serial=$(adb -d get-serialno)
usb=(adb -s "$serial")
dir=$("${usb[@]}" shell mktemp -d /data/local/tmp/meridian.XXXXXXXX | tr -d '\r')
[[ "$dir" =~ ^/data/local/tmp/meridian\.[a-zA-Z0-9]{8}$ ]] || exit 1
trap '"${usb[@]}" shell rm -rf "$dir"' EXIT
"${usb[@]}" push "$build/bench_stereo" "$dir/"
"${usb[@]}" shell "cd $dir && ./bench_stereo --csv timing.csv" "${args[@]}"
"${usb[@]}" pull "$dir/timing.csv" "$csv"
if [[ -n "$capture" ]]; then
    "${usb[@]}" pull "$dir/eyes/." "$capture/"
fi
