#!/bin/bash
# Run as: sudo ./uninstall.sh   Returns the fan to macOS, then removes everything.
set -uo pipefail
[ "$(id -u)" = 0 ] || { echo "Run with: sudo ./uninstall.sh"; exit 1; }
pkill -x "Fan Bar"
pkill -x MacMiniFan
for N in fanbar macminifan; do   # macminifan: the name before the rename
  L=local.$N.helper
  H=/Library/PrivilegedHelperTools/$N-helper
  launchctl bootout "system/$L" 2>/dev/null && sleep 2
  if [ -x "$H" ] && ! "$H" --reset; then echo "Could not return the fan to Auto. Restart the Mac, then run this again."; exit 1; fi
  rm -f "$H" "/Library/LaunchDaemons/$L.plist" "/var/run/$N.sock" "/var/log/$N.log"
done
rm -rf "/Applications/Fan Bar.app" "/Applications/Mac Mini Fan.app"
echo "Removed. macOS controls the fan."
