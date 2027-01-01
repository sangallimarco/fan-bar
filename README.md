# Mac Mini Fan

Menu bar fan control for the M1 Mac mini (Macmini9,1). One fan, three modes:

- **Automatic**: macOS decides (default)
- **Temperature Rule**: speeds up between two temperatures you choose (75-90 C to start with)
- **Fixed Speed**: 2000-4450 rpm

## Install

    ./build.sh
    sudo ./install.sh

Then open **Mac Mini Fan** from Applications. To start it at login, add it in
System Settings > General > Login Items. Remove everything with `sudo ./uninstall.sh`.

Do not run it together with Macs Fan Control or TG Pro: they change the same settings.

## How it works

The app has no admin rights. A small root helper (`/Library/PrivilegedHelperTools/macminifan-helper`) accepts only
`status`, `auto`, `fixed <rpm>` and `curve <start> <full>`, and only from the account that installed it.

The helper returns the fan to macOS when the app quits or stops responding (10 s), before sleep, when a sensor fails,
when macOS rejects a change, and when the helper starts or stops. At 100 C (peak sensor, two readings in a row) it
forces full speed in Rule and Fixed modes.

## Check after installing

1. Choose Fixed Speed > 3000 rpm. The fan reading should climb to about 3000 within a few seconds.
2. Choose Automatic. It should fall back towards 1700.
3. Choose 3000 rpm again and quit the app. Reopen it after 15 s: it should be back near 1700.

Log: `/var/log/macminifan.log`. Tests (simulated fan, no sudo): `python3 test.py`

It uses undocumented Apple controls, so a macOS update could stop it working.
