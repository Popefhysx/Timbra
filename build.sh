#!/bin/zsh
# Builds Timbra.app into ./build.noindex and, with --install, copies it to ~/Applications.
# Self-test after installing:  open -W ~/Applications/Timbra.app --args --selftest /tmp/recorder-selftest.txt
set -euo pipefail
cd "$(dirname "$0")"

# Voice Clean runs DeepFilterNet's own command-line build (MIT/Apache-2.0). It is fetched once
# from the project's GitHub release into Vendor/ (not committed: 28 MB) and checked against a
# known SHA-256. Without it the app still builds; Voice Clean then says it isn't installed.
dfn=Vendor/deep-filter
dfn_url=https://github.com/Rikorose/DeepFilterNet/releases/download/v0.5.6/deep-filter-0.5.6-aarch64-apple-darwin
dfn_sha=4601e7f4e4c03e59a4c5b5000216ef3add3e808799cfccd95e14e83ea4611081
if [[ ! -x $dfn && "$(uname -m)" == arm64 ]]; then
    mkdir -p Vendor
    echo "Downloading DeepFilterNet for Voice Clean (28 MB, once)..."
    # gh is used when present: it was much faster than plain curl on this connection.
    if command -v gh >/dev/null && gh release download v0.5.6 -R Rikorose/DeepFilterNet -p "${dfn_url:t}" -O "$dfn.part" --clobber 2>/dev/null \
       || curl -fL --retry 2 --connect-timeout 20 --progress-bar "$dfn_url" -o "$dfn.part"; then :; fi
    if [[ -f "$dfn.part" && "$(shasum -a 256 "$dfn.part" | cut -d' ' -f1)" == $dfn_sha ]]; then
        mv "$dfn.part" "$dfn" && chmod +x "$dfn"
    else
        rm -f "$dfn.part"; echo "warning: couldn't fetch DeepFilterNet; building without Voice Clean" >&2
    fi
fi

# Split Stems runs Meta's Demucs (htdemucs, 4 sources) through demucs.cpp (MIT), built here
# into one small tool against Apple's Accelerate. Sources and model weights (84 MB) are fetched
# once into Vendor/ at pinned versions; the weights are checked against a known SHA-256.
# Without them the app still builds; Split Stems then says it isn't installed.
stems=Vendor/recorder-stems
stems_model=Vendor/models/ggml-model-htdemucs-4s-f16.bin
stems_model_sha=72b17c42d308982ddb5069bc3bf48b81a5aac4cb6516e4366c0fa7cef6df0064
demucs_commit=4edae497a114de1ccb17ac9b4a2b8fc0144714d7
eigen_commit=dd8c71e62852b2fe429edb6682ac91fd1c578a26
if [[ "$(uname -m)" == arm64 ]]; then
    if [[ ! -f Vendor/demucs.cpp/src/model.hpp ]]; then
        echo "Downloading demucs.cpp for Split Stems (2 MB, once)..."
        rm -rf Vendor/demucs.cpp
        git clone -q https://github.com/sevagh/demucs.cpp.git Vendor/demucs.cpp && git -C Vendor/demucs.cpp checkout -q $demucs_commit || rm -rf Vendor/demucs.cpp
    fi
    if [[ -d Vendor/demucs.cpp && ! -f Vendor/demucs.cpp/vendor/eigen/Eigen/Core ]]; then
        echo "Downloading Eigen (3 MB, once)..."
        mkdir -p Vendor/demucs.cpp/vendor/eigen
        curl -fsSL --retry 2 "https://gitlab.com/libeigen/eigen/-/archive/$eigen_commit/eigen.tar.gz" \
            | tar -xz -C Vendor/demucs.cpp/vendor/eigen --strip-components=1 || true
    fi
    if [[ ! -f $stems_model ]]; then
        echo "Downloading the Demucs model for Split Stems (84 MB, once)..."
        mkdir -p Vendor/models
        curl -fL --retry 2 --connect-timeout 20 --progress-bar -o "$stems_model.part" \
            https://huggingface.co/datasets/Retrobear/demucs.cpp/resolve/main/ggml-model-htdemucs-4s-f16.bin || true
        if [[ -f "$stems_model.part" && "$(shasum -a 256 "$stems_model.part" | cut -d' ' -f1)" == $stems_model_sha ]]; then
            mv "$stems_model.part" "$stems_model"
        else
            rm -f "$stems_model.part"; echo "warning: couldn't fetch the Demucs model; building without Split Stems" >&2
        fi
    fi
    if [[ -f Vendor/demucs.cpp/vendor/eigen/Eigen/Core && ( ! -x $stems || Tools/stems/recorder_stems.cpp -nt $stems ) ]]; then
        echo "Building the stem separator (about 30 s, once)..."
        d=Vendor/demucs.cpp
        clang++ -std=c++17 -Ofast -mcpu=apple-m1 -fno-unsafe-math-optimizations -freciprocal-math -fno-signed-zeros \
            -DNDEBUG -DEIGEN_USE_BLAS -w -I $d/src -I $d/cli-apps -I $d/vendor/eigen \
            $d/src/{crosstransformer,dsp,encdec,layers,lstm,model_apply,model_inference,model_load}.cpp \
            Tools/stems/recorder_stems.cpp -framework Accelerate -o $stems \
            || { rm -f $stems; echo "warning: couldn't build the stem separator" >&2; }
    fi
fi

swift build -c release
app=build.noindex/Timbra.app   # .noindex keeps Spotlight/Launchpad from listing a second copy
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp .build/release/Timbra "$app/Contents/MacOS/Timbra"
cp Resources/AppIcon.icns "$app/Contents/Resources/AppIcon.icns"
[[ -x $dfn ]] && cp "$dfn" "$app/Contents/MacOS/deep-filter"
if [[ -x $stems && -f $stems_model ]]; then
    cp "$stems" "$app/Contents/MacOS/recorder-stems"
    cp "$stems_model" "$app/Contents/Resources/htdemucs-4s.bin"
fi

cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>Timbra</string>
    <key>CFBundleDisplayName</key><string>Timbra</string>
    <key>CFBundleIdentifier</key><string>org.pope.recorder</string>
    <key>CFBundleExecutable</key><string>Timbra</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleIconFile</key><string>AppIcon</string>
    <key>CFBundleShortVersionString</key><string>1.0</string>
    <key>CFBundleVersion</key><string>1</string>
    <key>LSMinimumSystemVersion</key><string>15.0</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.music</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSMicrophoneUsageDescription</key>
    <string>Timbra records your audio interface or microphone onto tracks.</string>
</dict>
</plist>
PLIST

# Sign with the local self-signed certificate when present, so macOS keeps the
# microphone permission across rebuilds; otherwise fall back to ad-hoc signing.
identity="Pope Local Code Signing"
security find-identity -p codesigning | grep -q "\"$identity\"" || identity=-
# The helper is signed first: an app's signature covers the code nested inside it.
[[ -x "$app/Contents/MacOS/deep-filter" ]] && codesign --force --sign "$identity" "$app/Contents/MacOS/deep-filter"
[[ -x "$app/Contents/MacOS/recorder-stems" ]] && codesign --force --sign "$identity" "$app/Contents/MacOS/recorder-stems"
codesign --force --sign "$identity" "$app"
echo "built $app"

if [[ "${1:-}" == "--install" ]]; then
    mkdir -p ~/Applications
    rm -rf ~/Applications/Timbra.app
    rm -rf ~/Applications/Recorder.app      # the app's old name
    cp -R "$app" ~/Applications/
    echo "installed ~/Applications/Timbra.app"
fi
