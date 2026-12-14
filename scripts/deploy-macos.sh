#!/bin/bash
# macOS deployment script
# Usage: ./scripts/deploy-macos.sh "xTrust" "build" "arm64" "false"

set -euo pipefail

TARGET_NAME="${1:-xTrust}"
BUILD_DIR="${2:-build}"
ARCH="${3:-arm64}"
NIGHTLY="${4:-false}"
APP_PATH="$TARGET_NAME.app"

# Copy app bundle
rm -rf "$APP_PATH"
cp -R "$BUILD_DIR/$TARGET_NAME.app" .

# Bundle xtrust-core (local override via XTRUST_CORE_BINARY or download from GitHub Releases)
CORE_ARCH="${ARCH}"
if [ "$ARCH" = "x86_64" ]; then
    CORE_ARCH="amd64"
fi

if [ -n "${XTRUST_CORE_BINARY:-}" ] && [ -f "$XTRUST_CORE_BINARY" ]; then
    cp "$XTRUST_CORE_BINARY" "$APP_PATH/Contents/MacOS/xtrust-core"
    chmod +x "$APP_PATH/Contents/MacOS/xtrust-core"
else
    CORE_RELEASE_PATH="latest/download"
    if [ "$NIGHTLY" = "true" ]; then
        CORE_RELEASE_PATH="download/nightly"
    fi

    curl -fsSLO "https://github.com/Jaaayden/xtrust-core/releases/$CORE_RELEASE_PATH/xtrust-core-darwin-$CORE_ARCH.zip"
    unzip -o "xtrust-core-darwin-$CORE_ARCH.zip"
    rm -f "xtrust-core-darwin-$CORE_ARCH.zip"

    cp xtrust-core "$APP_PATH/Contents/MacOS/"
    chmod +x "$APP_PATH/Contents/MacOS/xtrust-core"
    rm -f xtrust-core
fi

# Run macdeployqt
macdeployqt "$APP_PATH"

# Remove unused optional Qt plugins that bloat the bundle
rm -f "$APP_PATH/Contents/PlugIns/imageformats/libqpdf.dylib"
rm -f "$APP_PATH/Contents/PlugIns/imageformats/libqsvg.dylib"
rm -f "$APP_PATH/Contents/PlugIns/iconengines/libqsvgicon.dylib"
rm -rf "$APP_PATH/Contents/Frameworks/QtSvg.framework"
rm -f "$APP_PATH/Contents/PlugIns/networkinformation/libqglib.dylib"

# Dynamically prune orphaned GLib helper dylibs if no remaining Mach-O binary references them
for orphan in libgio-2.0.0.dylib libgobject-2.0.0.dylib libgmodule-2.0.0.dylib libgthread-2.0.0.dylib; do
    orphan_path="$APP_PATH/Contents/Frameworks/$orphan"
    if [ ! -f "$orphan_path" ]; then
        continue
    fi
    referenced=0
    while IFS= read -r -d '' macho; do
        case "$(basename "$macho")" in
            libgio-2.0.0.dylib|libgobject-2.0.0.dylib|libgmodule-2.0.0.dylib|libgthread-2.0.0.dylib)
                continue
                ;;
        esac
        file_output="$(file "$macho")"
        if [[ "$file_output" != *"Mach-O"* ]]; then
            continue
        fi
        if otool -L "$macho" 2>/dev/null | grep -q "$orphan"; then
            referenced=1
            break
        fi
    done < <(find "$APP_PATH/Contents/MacOS" "$APP_PATH/Contents/PlugIns" "$APP_PATH/Contents/Frameworks" -type f -print0 2>/dev/null)
    if [ "$referenced" -eq 0 ]; then
        rm -f "$orphan_path"
    fi
done

# Reduce bundle size by stripping unused slices from universal Mach-O binaries.
while IFS= read -r -d '' binary; do
    file_output="$(file "$binary")"
    if [[ "$file_output" != *"Mach-O universal binary"* ]]; then
        continue
    fi

    lipo_info="$(lipo -info "$binary" 2>/dev/null || true)"
    if [[ "$lipo_info" != *"$ARCH"* ]]; then
        echo "Skipping universal binary without $ARCH slice: $binary" >&2
        continue
    fi

    original_mode="$(stat -f%Lp "$binary")"
    thin_output="$(mktemp)"
    lipo "$binary" -thin "$ARCH" -output "$thin_output"
    chmod "$original_mode" "$thin_output"
    mv "$thin_output" "$binary"
done < <(find "$APP_PATH" -type f -print0)

# Ensure main executable has @executable_path/../Frameworks in LC_RPATH
MAIN_BIN="$APP_PATH/Contents/MacOS/$TARGET_NAME"
if ! otool -l "$MAIN_BIN" | grep -A2 LC_RPATH | grep -q '@executable_path/../Frameworks'; then
    install_name_tool -add_rpath '@executable_path/../Frameworks' "$MAIN_BIN"
fi

# Rewrite any @executable_path/../Frameworks/ references inside bundled frameworks/plugins to @rpath/
while IFS= read -r -d '' macho; do
    file_output="$(file "$macho")"
    if [[ "$file_output" != *"Mach-O"* ]]; then
        continue
    fi

    modified=0
    current_id="$(otool -D "$macho" 2>/dev/null | sed -n '2p' || true)"
    if [[ "$current_id" == @executable_path/../Frameworks/* ]]; then
        new_id="@rpath/${current_id#@executable_path/../Frameworks/}"
        install_name_tool -id "$new_id" "$macho"
        modified=1
    fi

    while IFS= read -r dep; do
        if [[ "$dep" == @executable_path/../Frameworks/* ]]; then
            new_dep="@rpath/${dep#@executable_path/../Frameworks/}"
            install_name_tool -change "$dep" "$new_dep" "$macho"
            modified=1
        fi
    done < <(otool -L "$macho" | tail -n +2 | awk '{print $1}')

    if [[ "$modified" -eq 1 ]]; then
        codesign --force --sign - "$macho" >/dev/null 2>&1 || true
    fi
done < <(find "$APP_PATH/Contents/Frameworks" "$APP_PATH/Contents/PlugIns" -type f -print0 2>/dev/null)

# Strip local symbols and refresh ad-hoc signature on main binary after rpath/lipo adjustments
strip -x "$MAIN_BIN" >/dev/null 2>&1 || true
codesign --force --sign - "$MAIN_BIN" >/dev/null 2>&1 || true

# macdeployqt has a bug that it doesn't copy the Qt translations to the bundle
# so we need to copy them manually (keep only zh_CN and en to keep bundle slim)
QT_TRANSLATIONS=$(qmake -query QT_INSTALL_TRANSLATIONS)
mkdir -p "$APP_PATH/Contents/translations"
if [ -d "$QT_TRANSLATIONS" ]; then
    for qm in qtbase_zh_CN.qm qtbase_en.qm; do
        if [ -f "$QT_TRANSLATIONS/$qm" ]; then
            cp "$QT_TRANSLATIONS/$qm" "$APP_PATH/Contents/translations/"
        fi
    done
fi

echo "Final app bundle size:"
du -sh "$APP_PATH"
