#!/bin/bash
# Linux deployment script
# Usage: ./scripts/deploy-linux.sh "xTrust" "xTrust" "build" "x86_64" "false"

set -euo pipefail

TARGET_NAME="${1:-xTrust}"
DISPLAY_NAME="${2:-xTrust}"
BUILD_DIR="${3:-build}"
ARCH="${4:-x86_64}"
NIGHTLY="${5:-false}"

# Determine AppImage tool architecture
if [ "$ARCH" = "x86_64" ]; then
    APPIMAGE_ARCH="x86_64"
else
    APPIMAGE_ARCH="aarch64"
fi

# Install dependencies
sudo apt-get install -y libxcb-cursor0 fuse

# Download linuxdeploy tools if not present
if [ ! -f linuxdeploy ]; then
    wget -O linuxdeploy "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-$APPIMAGE_ARCH.AppImage"
fi

if [ ! -f linuxdeploy-plugin-qt ]; then
    wget -O linuxdeploy-plugin-qt "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-$APPIMAGE_ARCH.AppImage"
fi

chmod a+x linuxdeploy linuxdeploy-plugin-qt

# Create AppDir structure
mkdir -p AppDir/usr/bin AppDir/usr/lib AppDir/usr/share/applications AppDir/usr/share/icons/hicolor/scalable/apps

# Copy executable
cp "$BUILD_DIR/$TARGET_NAME" AppDir/usr/bin/

# Copy libnss3 libraries (for QtWebEngine in Ubuntu 22.04)
# Ubuntu 24.04 move them to /usr/lib/aarch64-linux-gnu or /usr/lib/x86_64-linux-gnu, so no need to special case them
if [ -d "/usr/lib/$APPIMAGE_ARCH-linux-gnu/nss" ]; then
    cp -R "/usr/lib/$APPIMAGE_ARCH-linux-gnu/nss/" AppDir/usr/lib/
fi

# Download and extract xtrust-core
CORE_ARCH="${ARCH}"
if [ "$ARCH" = "x86_64" ]; then
    CORE_ARCH="amd64"
fi

CORE_RELEASE_PATH="latest/download"
if [ "$NIGHTLY" = "true" ]; then
    CORE_RELEASE_PATH="download/nightly"
fi

wget -O "xtrust-core-linux-$CORE_ARCH.zip" "https://github.com/Jaaayden/xtrust-core/releases/$CORE_RELEASE_PATH/xtrust-core-linux-$CORE_ARCH.zip"
unzip -o "xtrust-core-linux-$CORE_ARCH.zip"
cp xtrust-core AppDir/usr/bin/
chmod +x AppDir/usr/bin/xtrust-core
rm "xtrust-core-linux-$CORE_ARCH.zip"

# Copy icon
cp resource/icon.png "AppDir/usr/share/icons/hicolor/scalable/apps/$TARGET_NAME.png"

# Create desktop file
cat > "AppDir/usr/share/applications/$TARGET_NAME.desktop" <<EOF
[Desktop Entry]
Name=$DISPLAY_NAME
Exec=$TARGET_NAME
Icon=$TARGET_NAME
Type=Application
Categories=Network;Security;
EOF

# Build AppDir via linuxdeploy first, trim unused Qt locales/translations/plugins, then pack AppImage
export EXTRA_QT_PLUGINS="waylandcompositor"
export EXTRA_PLATFORM_PLUGINS="libqwayland.so"
./linuxdeploy --appdir AppDir --plugin qt

while IFS= read -r -d '' locales_dir; do
    find "$locales_dir" -maxdepth 1 -type f -name '*.pak' \
        ! -name 'zh-CN.pak' ! -name 'en-US.pak' -delete
done < <(find AppDir -type d -name 'qtwebengine_locales' -print0 2>/dev/null)

while IFS= read -r -d '' trans_dir; do
    find "$trans_dir" -maxdepth 1 -type f -name '*.qm' \
        ! -name '*zh_CN*.qm' ! -name '*en*.qm' -delete
done < <(find AppDir -type d -name 'translations' -print0 2>/dev/null)

rm -f \
    AppDir/usr/plugins/imageformats/libqpdf.so \
    AppDir/usr/plugins/imageformats/libqsvg.so \
    AppDir/usr/plugins/imageformats/libqtiff.so \
    AppDir/usr/plugins/imageformats/libqwebp.so \
    AppDir/usr/plugins/iconengines/libqsvgicon.so

strip --strip-unneeded "AppDir/usr/bin/$TARGET_NAME" >/dev/null 2>&1 || true

echo "Trimmed AppDir size:"
du -sh AppDir

./linuxdeploy --appdir AppDir --output appimage
