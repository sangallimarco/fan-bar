# fan-bar

[![Tests](https://github.com/sangallimarco/fan-bar/actions/workflows/test.yml/badge.svg)](https://github.com/sangallimarco/fan-bar/actions/workflows/test.yml)

Control the fans of an M1 Mac mini or a 14-inch M2 Max MacBook Pro from the menu bar. Leave it to macOS, let it
speed up as the CPU gets hotter, or set a fixed speed.

Use it to keep the Mac cooler during long jobs, such as video renders.

## What you need

- A Mac mini with the M1 chip (2020, `Macmini9,1`) or a 14-inch MacBook Pro with the M2 Max
  chip (2023, `Mac14,5`). The installer stops on any other Mac.
- Apple's Command Line Tools. If you don't have them, run `xcode-select --install`.
- An administrator account on the Mac

Built and used on macOS 27.2. Don't run it together with Macs Fan Control or TG Pro:
they change the same settings.

## 1. Install

Open Terminal, paste this and press Enter:

```bash
git clone git@github.com:sangallimarco/fan-bar.git && cd fan-bar && ./build.sh && sudo ./install.sh
```

Type your Mac password when it asks. Nothing appears while you type it.

**It worked** when you see `Installed. Open 'Fan Bar' from Applications.`

Open **Fan Bar**. A fan icon and the CPU temperature appear in the menu bar.

## 2. Choose a mode

Click the fan icon:

| Mode                  | What it does                                                | Good for        |
| --------------------- | ----------------------------------------------------------- | --------------- |
| **Automatic (macOS)** | macOS controls the fan, as if the app were not there        | Silence         |
| **Temperature Rule**  | Speeds the fan up between two temperatures, 75 and 90 °C    | Everyday use    |
| **Fixed Speed**       | Holds one speed: 2000 to 4450 rpm (mini), 2500 to 6800 (MacBook Pro) | Long renders    |

Change the rule with **Speed Up From** and **Full Speed At**.

The rule follows the CPU, not the graphics chip. If the fan stays slow during a
render, use **Fixed Speed > 3000 rpm** (5000 or more on the MacBook Pro).

On the MacBook Pro, both fans get the same speed. macOS may already run them faster than
the rule or a low fixed speed would, for example when the graphics chip is hot. Compare the
speed in the menu on **Automatic** first: a lower setting means less cooling.

To start the app when you log in, add it in **System Settings > General > Login
Items**. It remembers the rule, but never a fixed speed.

## 3. Check it

1. Choose **Fixed Speed > 3000 rpm**. The fan speed in the menu climbs to about 3000.
2. Choose **Automatic (macOS)**. It falls back towards 1700 on
   the mini. On the MacBook Pro it goes to whatever macOS chooses.

## Is it safe?

The fan goes back to macOS when you quit the app, when the app stops responding,
before the Mac sleeps, and when a sensor fails. If the CPU reaches 100 °C, the fan
goes to full speed in every mode except Automatic, where macOS decides.

It uses controls that Apple does not document, so a macOS update could stop it
working. Use it at your own risk.

## Troubleshooting

| The menu says                                   | Try                                                                            |
| ----------------------------------------------- | ------------------------------------------------------------------------------ |
| `Helper not running: run install.sh`            | Run `sudo ./install.sh` again, then read `/var/log/fanbar.log`             |
| `macOS or another app took the fan back`        | Quit other fan apps, wait 30 seconds and choose the mode again                 |
| `macOS refused the change: back on Automatic`   | Restart the Mac. If it started after a macOS update, the update may have broken it |
| `Sensor problem: macOS is controlling the fan`  | Wait 30 seconds and choose the mode again. If it returns, restart the Mac      |
| `Could not return to Automatic. Restart the Mac` | Restart the Mac: macOS takes the fan back                                     |
| `Very hot: running at full speed`               | Normal above 100 °C. It slows down again below 92 °C                           |

## Moving from Mac Mini Fan

Fan Bar is the new name of Mac Mini Fan. In your existing folder:

```bash
git pull && ./build.sh && sudo ./install.sh
```

The installer removes the old app and helper, and your temperature rule is kept. If the
old app was in **Login Items**, remove it and add **Fan Bar**.

## Uninstall

In the folder you cloned:

```bash
sudo ./uninstall.sh
```

This gives the fan back to macOS and removes the app. If you added the app to Login
Items, remove it there too.

## More

[Advanced](docs/advanced.md) covers how it works, what the installer adds, the
safety limits, reading the status from Terminal and the tests.
