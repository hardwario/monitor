#!/bin/bash
# Builds the libcrypto that the macOS package ships, from the official OpenSSL source tarball
# (plan 0041 step 15, ADR-0342, ADR-0504). Windows: build-libcrypto.ps1 next to this script.
#
#   packaging/openssl/build-libcrypto.sh <out-dir>
#
# Version and SHA-256 of the tarball come from packaging/openssl/openssl.env; the tarball is checked
# before anything in it runs. Only the shared libcrypto is built: no libssl, no apps, no tests, no
# docs, nothing installed. Options (OPTIONS below): no loadable modules or engines, no legacy
# provider, and no automatic openssl.cnf: the library never reads a configuration file from the
# OPENSSLDIR compiled into it (on macOS a directory a user may be able to write, /usr/local/ssl by
# default), only what the application asks for.
#
# macOS: <out-dir>/libcrypto.3.dylib, universal (arm64 + x86_64, lipo), minimum macOS =
# CMAKE_OSX_DEPLOYMENT_TARGET of the macos-base preset in CMakePresets.json, install name
# @rpath/libcrypto.3.dylib, ad-hoc signed (an arm64 Mach-O must carry a signature to load; the
# release re-signs it with the app, packaging/macos/sign-and-notarize.sh). Needs the Xcode command
# line tools and perl (both on the GitHub macOS runners).
# Linux: <out-dir>/libcrypto.so.3 for the host, only to check this script and the options
# (the Linux packages use the system libcrypto, ADR-0342).
#
# Prints the output path and its SHA-256 (the value for -DHWIO_LIBCRYPTO_SHA256). Parallel jobs:
# $HWIO_OPENSSL_JOBS (default: the number of CPUs).
set -euo pipefail

if [ $# -ne 1 ]; then
    echo "usage: $0 <out-dir>" >&2
    exit 2
fi

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"
env_file="$here/openssl.env"

env_value() {
    local value
    value="$(sed -n "s/^$1=//p" "$env_file")"
    if [ -z "$value" ]; then
        echo "$env_file has no $1" >&2
        exit 1
    fi
    printf '%s' "$value"
}

sha256_of() {
    if command -v sha256sum > /dev/null; then
        sha256sum < "$1" | cut -d ' ' -f1 # stdin: no "\" prefix for a path with backslashes
    else
        shasum -a 256 "$1" | cut -d ' ' -f1
    fi
}

version="$(env_value OPENSSL_VERSION)"
expected_sha256="$(env_value OPENSSL_SHA256)"
[[ "$version" =~ ^3\.5\.[0-9]+$ ]] || { echo "OPENSSL_VERSION $version is not an OpenSSL 3.5 LTS release (ADR-0504)" >&2; exit 1; }
[[ "$expected_sha256" =~ ^[0-9a-f]{64}$ ]] || { echo "OPENSSL_SHA256 is not a SHA-256: $expected_sha256" >&2; exit 1; }

OPTIONS=(shared no-apps no-tests no-docs no-module no-engine no-legacy no-autoload-config no-makedepend)

case "$(uname -s)" in
    Darwin)
        os=macos
        output=libcrypto.3.dylib
        jobs="${HWIO_OPENSSL_JOBS:-$(sysctl -n hw.ncpu)}"
        min_macos="$(grep -o '"CMAKE_OSX_DEPLOYMENT_TARGET": *"[0-9.]*"' "$root/CMakePresets.json" \
            | sed 's/.*"\([0-9.]*\)"$/\1/' | sort -u)"
        [[ "$min_macos" =~ ^[0-9]+\.[0-9]+$ ]] \
            || { echo "No single CMAKE_OSX_DEPLOYMENT_TARGET in CMakePresets.json: '$min_macos'" >&2; exit 1; }
        ;;
    Linux)
        os=linux
        output=libcrypto.so.3
        jobs="${HWIO_OPENSSL_JOBS:-$(nproc)}"
        ;;
    *)
        echo "Unsupported OS $(uname -s): Windows uses packaging/openssl/build-libcrypto.ps1" >&2
        exit 1
        ;;
esac

mkdir -p "$1"
out_dir="$(cd "$1" && pwd)"
work="$(mktemp -d "${TMPDIR:-/tmp}/hwio-openssl.XXXXXX")"
trap 'rm -rf "$work"' EXIT

# The official download (openssl.org redirects to the release asset on GitHub).
tarball="$work/openssl-$version.tar.gz"
curl -fsSL --retry 3 -o "$tarball" "https://www.openssl.org/source/openssl-$version.tar.gz"
actual_sha256="$(sha256_of "$tarball")"
if [ "$actual_sha256" != "$expected_sha256" ]; then
    echo "openssl-$version.tar.gz: SHA-256 $actual_sha256, expected $expected_sha256" >&2
    exit 1
fi
echo "openssl-$version.tar.gz: SHA-256 verified"
tar -xzf "$tarball" -C "$work"
src="$work/openssl-$version"

# One out-of-tree build per architecture; `build_generated` first (no-makedepend), then only the
# shared libcrypto target.
build_one() {
    local target="$1" dir="$2"
    shift 2
    mkdir -p "$dir"
    (
        cd "$dir"
        perl "$src/Configure" "$target" "${OPTIONS[@]}" "$@"
        make -j"$jobs" build_generated
        make -j"$jobs" "$output"
    )
}

if [ "$os" = macos ]; then
    export MACOSX_DEPLOYMENT_TARGET="$min_macos"
    thin=()
    for arch in arm64 x86_64; do
        build_one "darwin64-$arch-cc" "$work/build-$arch" "-mmacosx-version-min=$min_macos"
        lib="$work/build-$arch/$output"
        install_name_tool -id "@rpath/$output" "$lib"
        minos="$(otool -l "$lib" | awk '/LC_BUILD_VERSION/ { found = 1 } found && $1 == "minos" { print $2; exit }')"
        if [ "$minos" != "$min_macos" ]; then
            echo "$arch: minimum macOS $minos, expected $min_macos" >&2
            exit 1
        fi
        thin+=("$lib")
    done
    lipo -create "${thin[@]}" -output "$out_dir/$output"
    # install_name_tool invalidated the linker's ad-hoc signature.
    codesign --force --sign - "$out_dir/$output"
    codesign --verify --strict "$out_dir/$output"
    archs="$(lipo -archs "$out_dir/$output")"
    if [[ " $archs " != *" arm64 "* || " $archs " != *" x86_64 "* ]]; then
        echo "$output is not universal: $archs" >&2
        exit 1
    fi
    install_name="$(otool -D "$out_dir/$output" | sed -n '2p')"
    if [ "$install_name" != "@rpath/$output" ]; then
        echo "install name $install_name, expected @rpath/$output" >&2
        exit 1
    fi
    # Only the system library: nothing from Homebrew or the build machine.
    # A universal file lists each architecture under a "<file> (architecture …):" header; only
    # the indented lines are libraries.
    if otool -L "$out_dir/$output" | grep -E '^[[:space:]]' | awk '{ print $1 }' \
        | grep -v -e "^@rpath/$output\$" -e '^/usr/lib/libSystem\.B\.dylib$' | grep -q .; then
        echo "$output links an unexpected library:" >&2
        otool -L "$out_dir/$output" >&2
        exit 1
    fi
    echo "Architectures: $archs, minimum macOS $min_macos, install name $install_name"
else
    build_one linux-"$(uname -m)" "$work/build"
    cp "$work/build/$output" "$out_dir/$output"
fi

echo "OpenSSL $version libcrypto: $out_dir/$output"
echo "SHA-256: $(sha256_of "$out_dir/$output")"
