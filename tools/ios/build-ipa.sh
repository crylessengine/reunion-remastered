#!/usr/bin/env bash
# Builds the iPad app: configures and builds the iOS app bundle, stages it
# under build/ios/ipa, copies the game data in when a DATA_DIR is given, and
# zips it into build/ios/reunion-ios.ipa.
#
#   tools/ios/build-ipa.sh [DATA_DIR]
#
# DATA_DIR is the port's imported data folder: the `data` folder in the
# player folder of a desktop build. Without it the app has no game data.
# Needs macOS with Xcode and the iOS SDK, and Homebrew's llvm, ninja and
# cmake. Signs nothing: the IPA comes out unsigned.
set -euo pipefail

cd "$(dirname "$0")/../.."

if [[ $(uname) != Darwin ]]; then
    echo "build-ipa: needs macOS with Xcode and the iOS SDK" >&2
    exit 1
fi
if ! xcrun --sdk iphoneos --show-sdk-path >/dev/null; then
    echo "build-ipa: no iOS SDK found: needs Xcode with the iOS SDK" >&2
    echo "  sudo xcode-select -s /Applications/Xcode.app" >&2
    exit 1
fi

# The code needs Clang 19+ for C23 constexpr; Apple's clang may be older.
cc=""
if llvm_prefix=$(brew --prefix llvm 2>/dev/null) && [[ -x $llvm_prefix/bin/clang ]]; then
    cc="$llvm_prefix/bin/clang"
fi
if [[ -z $cc ]] || ! command -v cmake >/dev/null || ! command -v ninja >/dev/null; then
    echo "build-ipa: needs Homebrew's llvm, ninja and cmake:" >&2
    echo "  brew install llvm ninja cmake" >&2
    exit 1
fi
export CC="$cc" OBJC="$cc"

cmake --preset ios
cmake --build --preset ios

rm -rf build/ios/ipa
mkdir -p build/ios/ipa/Payload
cp -R build/ios/reunion.app build/ios/ipa/Payload/

data_dir=${1:-}
if [[ -n $data_dir ]]; then
    if [[ ! -d $data_dir || ! -d $data_dir/GRAFIKA || ! -f $data_dir/import.ini ]]; then
        echo "build-ipa: DATA_DIR must be the port's imported data folder:" >&2
        echo "  the data folder in the player folder of a desktop build, e.g." >&2
        echo "  %APPDATA%\\Reunion\\Reunion\\data on Windows or" >&2
        echo "  ~/Library/Application Support/Reunion/Reunion/data on macOS" >&2
        exit 1
    fi
    cp -R "$data_dir" build/ios/ipa/Payload/reunion.app/data
    find build/ios/ipa/Payload/reunion.app/data -name .DS_Store -delete
else
    echo "build-ipa: warning: no DATA_DIR, the app will have no game data" >&2
fi

(cd build/ios/ipa && zip -qr ../reunion-ios.ipa Payload)
echo "build-ipa: build/ios/reunion-ios.ipa"
echo "The IPA is unsigned: sign and install it with Sideloadly (or AltStore)"
echo "and an Apple ID; a free Apple ID's install lasts 7 days."