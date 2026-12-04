#!/bin/sh
# Packages the builder window: build/NFS Porsche Builder.app. It carries the port's source as of HEAD
# (git archive: committed files only, no game files) and builds the game from that.
set -e
cd "$(dirname "$0")/../.."
APP="build/NFS Porsche Builder.app"
rm -rf "$APP"; mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources/source"
swiftc -O -parse-as-library -target arm64-apple-macos13.0 -o "$APP/Contents/MacOS/builder" tools/builder/Builder.swift
git archive HEAD | tar -x -C "$APP/Contents/Resources/source"
git rev-parse --short HEAD > "$APP/Contents/Resources/source/tools/builder/REVISION"
ICONSET=build/BuilderIcon.iconset; rm -rf "$ICONSET"; mkdir -p "$ICONSET"
# the project's icon (tools/app/icon.png, 1024 px); a local build/icon_source/icon.png wins (to try another)
SRC=tools/app/icon.png
[ ! -f build/icon_source/icon.png ] || SRC=build/icon_source/icon.png
for s in 16 32 128 256 512; do
  sips -z $s $s "$SRC" --out "$ICONSET/icon_${s}x${s}.png" >/dev/null
  d=$((s * 2)); sips -z $d $d "$SRC" --out "$ICONSET/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/AppIcon.icns"; rm -rf "$ICONSET"
cat > "$APP/Contents/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>NFS Porsche Builder</string>
  <key>CFBundleIdentifier</key><string>local.nfspu.builder</string>
  <key>CFBundleExecutable</key><string>builder</string>
  <key>CFBundleIconFile</key><string>AppIcon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$(cat VERSION)</string>
  <key>LSMinimumSystemVersion</key><string>13.0</string>
  <key>NSHighResolutionCapable</key><true/>
</dict></plist>
P
codesign --force --deep --sign - "$APP" >/dev/null 2>&1 || true
echo "built $APP ($(du -sh "$APP" | cut -f1))"
