#!/bin/bash
# Run as: sudo ./uninstall.sh   Returns the fan to macOS, then removes everything.
set -uo pipefail
[ "$(id -u)" = 0 ] || { echo "Run with: sudo ./uninstall.sh"; exit 1; }
L=local.macminifan.helper
H=/Library/PrivilegedHelperTools/macminifan-helper
pkill -x MacMiniFan
launchctl bootout system/$L 2>/dev/null; sleep 2
if [ -x "$H" ] && ! "$H" --reset; then echo "Could not return the fan to Auto. Restart the Mac, then run this again."; exit 1; fi
rm -f "$H" "/Library/LaunchDaemons/$L.plist" /var/run/macminifan.sock /var/log/macminifan.log
rm -rf "/Applications/Mac Mini Fan.app"
echo "Removed. macOS controls the fan."
