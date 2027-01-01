# Advanced

## How it works

There are two parts:

- **The app** (`src/main.swift`) shows the menu. It has no administrator rights.
- **The helper** (`src/helper.c`) runs as root, because macOS only lets root change the
  fan. It owns the temperature rule and every safety check.

The app sends its chosen mode to the helper every 2 seconds. If those messages stop
for 10 seconds, the helper gives the fan back to macOS.

The helper accepts four commands, and only from root or the account that installed it:

| Command                | Accepts                                                      |
| ---------------------- | ------------------------------------------------------------ |
| `status`               |                                                              |
| `auto`                 |                                                              |
| `fixed <rpm>`          | Within the fan's limits: 1700 to 4499 (mini), 2317 to 6800 (MacBook Pro) |
| `curve <start> <full>` | Temperatures from 40 to 95 °C, at least 5 °C apart           |

There is no command to write any other hardware setting.

## Safety limits

- **Heat:** full speed when the hottest sensor reads 100 °C twice in a row, until it is
  below 92 °C. It applies in Temperature Rule and Fixed Speed.
- **Errors:** after a failed sensor, a rejected change, or three readings in a row
  showing that something else changed the fan, it returns to Automatic and waits 30
  seconds.
- **Start and stop:** the helper sets Automatic when it starts and when it stops. macOS
  restarts it if it crashes.
- **Sleep:** it returns to Automatic before sleep. Your mode comes back after waking.

The rule smooths out short temperature spikes and slows the fan gradually.

## What the installer adds

| Path                                                     | What it is                 |
| -------------------------------------------------------- | -------------------------- |
| `/Applications/Mac Mini Fan.app`                         | The app                    |
| `/Library/PrivilegedHelperTools/macminifan-helper`       | The helper                 |
| `/Library/LaunchDaemons/local.macminifan.helper.plist`   | Starts the helper at boot  |
| `/var/run/macminifan.sock`                               | How the app reaches it     |
| `/var/log/macminifan.log`                                | The helper's log           |

`uninstall.sh` removes all of them.

## Read the status from Terminal

```bash
echo status | nc -U -w 2 /var/run/macminifan.sock
```

`rpm` is the real fan speed, `target` is the speed asked for, and `manual=0` means
macOS has control. On a Mac with two fans, `rpm2` and `target2` are the second fan.

## Sensors

Sensor names differ per chip, so `models[]` in `src/smc.c` has a list for each Mac. The
rule uses the average reading of the hottest core, and the heat limit uses its peak reading.

| Mac                            | Average                                     | Peak                                        |
| ------------------------------ | ------------------------------------------- | ------------------------------------------- |
| Mac mini, M1 (`Macmini9,1`)    | `Tp2a` to `Tp9a`                            | `Tp2x` to `Tp9x`                            |
| MacBook Pro, M2 Max (`Mac14,5`) | `Tp01` `05` `09` `0D` `0X` `0b` `0f` `0j`, `Te05` | `Tp02` `06` `0A` `0E` `0Y` `0c` `0g` `0k`, `Te06` |

On the M2 Max, an idle performance core powers off and reads under 10 °C. Those readings
are skipped, and the efficiency cores (`Te05`, `Te06`) stay on.

Each fan is set through `F0Md` (mode) and `F0Tg` (target speed), and `F1Md` and `F1Tg` for
the second fan. To support another Mac, check its sensors under load, then add it to
`models[]` and to `install.sh`.

## Tests

```bash
./build.sh && python3 test.py
```

They take about 30 seconds, use a simulated fan and need no administrator rights, so
they run on any Mac. GitHub runs them on every push to `main` and every pull request. One
test briefly shows a second fan icon in the menu bar. They do not cover the
installer, real sleep and wake, or the real fan.

## Update

```bash
git pull && ./build.sh && sudo ./install.sh
```

The installer closes the app, so open it again afterwards.
