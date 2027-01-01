#!/bin/bash
# Builds the helper and the menu bar app into ./build. Does not need sudo.
set -euo pipefail
cd "$(dirname "$0")"
A="build/Fan Bar.app/Contents"
rm -rf build && mkdir -p "$A/MacOS" "$A/Resources"
clang -O2 -Wall -Wextra -Werror -o build/fanbar-helper src/helper.c src/smc.c -framework IOKit -framework CoreFoundation
clang -O2 -Wall -Wextra -Werror -c -o build/smc.o src/smc.c
swiftc -O -swift-version 5 -import-objc-header src/smc.h -o "$A/MacOS/Fan Bar" src/main.swift build/smc.o -framework IOKit
swiftc -swift-version 5 -o build/icon src/icon.swift
build/icon build/AppIcon.iconset
iconutil -c icns -o "$A/Resources/AppIcon.icns" build/AppIcon.iconset
cat > "$A/Info.plist" <<'P'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>Fan Bar</string>
<key>CFBundleIdentifier</key><string>local.fanbar.app</string>
<key>CFBundleIconFile</key><string>AppIcon</string>
<key>CFBundleName</key><string>Fan Bar</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>1.0</string>
<key>LSUIElement</key><true/>
</dict></plist>
P
plutil -lint -s "$A/Info.plist"
codesign --force -s - build/fanbar-helper
codesign --force -s - "build/Fan Bar.app"
echo "Built in $(pwd)/build"
