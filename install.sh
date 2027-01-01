#!/bin/bash
# Run as: sudo ./install.sh   (after ./build.sh)
set -euo pipefail
cd "$(dirname "$0")"
L=local.fanbar.helper
H=/Library/PrivilegedHelperTools/fanbar-helper
D=/Library/LaunchDaemons/$L.plist
APP="/Applications/Fan Bar.app"
[ "$(id -u)" = 0 ] && [ "${SUDO_UID:-0}" -gt 0 ] || { echo "Run this from your own account with: sudo ./install.sh"; exit 1; }
case "$(sysctl -n hw.model)" in
  Macmini9,1|Mac14,5) ;;   # keep in step with models[] in src/smc.c
  *) echo "This only supports the M1 Mac mini and the 14-inch MacBook Pro with M2 Max."; exit 1 ;;
esac
[ -x build/fanbar-helper ] && [ -d "build/Fan Bar.app" ] || { echo "Run ./build.sh first."; exit 1; }

# Before the rename this was "Mac Mini Fan". Two helpers would fight over the fans, so remove the old one first.
OLD_H=/Library/PrivilegedHelperTools/macminifan-helper
OLD_D=/Library/LaunchDaemons/local.macminifan.helper.plist
OLD_APP="/Applications/Mac Mini Fan.app"
if [ -e "$OLD_H" ] || [ -e "$OLD_D" ] || [ -d "$OLD_APP" ]; then
  pkill -x MacMiniFan || true
  launchctl bootout system/local.macminifan.helper 2>/dev/null && sleep 2 || true
  if [ -x "$OLD_H" ] && ! "$OLD_H" --reset; then
    echo "The old Mac Mini Fan could not return the fan to Auto. Restart the Mac, then run this again."; exit 1
  fi
  rm -f "$OLD_H" "$OLD_D" /var/run/macminifan.sock /var/log/macminifan.log
  rm -rf "$OLD_APP"
  echo "Removed the old Mac Mini Fan."
fi

pkill -x "Fan Bar" || true
launchctl bootout system/$L 2>/dev/null && sleep 2 || true
[ -d /Library/PrivilegedHelperTools ] || install -d -o root -g wheel -m 1755 /Library/PrivilegedHelperTools
install -o root -g wheel -m 755 build/fanbar-helper "$H"
cat > "$D" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>$L</string>
<key>ProgramArguments</key><array><string>$H</string><string>--uid</string><string>$SUDO_UID</string></array>
<key>RunAtLoad</key><true/>
<key>KeepAlive</key><true/>
<key>StandardErrorPath</key><string>/var/log/fanbar.log</string>
</dict></plist>
P
chown root:wheel "$D"; chmod 644 "$D"; plutil -lint -s "$D"
rm -rf "$APP"
ditto "build/Fan Bar.app" "$APP"
launchctl bootstrap system "$D"
for _ in 1 2 3 4 5; do [ -S /var/run/fanbar.sock ] && break; sleep 1; done
[ -S /var/run/fanbar.sock ] || { echo "The helper did not start. See /var/log/fanbar.log"; exit 1; }
echo "Installed. Open 'Fan Bar' from Applications."
