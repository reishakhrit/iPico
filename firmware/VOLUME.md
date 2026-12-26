# Volume

The box does not set the volume of the car or of the radio. It can change the volume of the iPhone, and it has its own gain setting.

## What the box does with the phone volume

- After the first phone connection since the Pico started, the box steps the phone volume with the iPhone's remote commands (VolUp and VolDown) towards about 90 % of the range (900 of 1000).
- Each step is at least 5 seconds after the previous one. The run stops after 24 commands or 2 minutes at most.
- A refused command is retried twice. Three accepted commands without a change of the volume stop the run.
- The adjustment runs once per start of the Pico. The flag is kept in RAM, and every reset (power on, watchdog reset or BOOTSEL reset) clears it. Changing the phone volume later does not start a new adjustment until the next reset.
- The car's volume control is not changed.
- The box reads the phone's volume from the iPhone; `status` shows the last value.

The code is in `vol_ramp.c` and `vol_ramp.h`; the start rules are in `bt/bt_vr.c`.

## The box's own gain (`vol`)

The console command `vol 0..100` sets the box's own software gain. 100 is unchanged and is the default. It does not change the phone volume.

The command `vol auto on|off` (a gain for a low phone volume) is in the source code but is not in the release build (`PROBE_MAKEUP_GAIN` is 0).

## AVRCP

AVRCP (another Bluetooth volume profile) is off in the release build.

## What is not verified

- Whether the iPhone reports the volume and follows the commands in a real car: the check is still to be done.
- Whether the 90 % level is reached in a car.
- Whether the iPhone also reduces the Bluetooth sound itself.

## Why the adjustment runs after any reset

The project's first wish was that the adjustment runs only after the Pico has lost power. The code clears the flag after any reset, so the adjustment can also run after a watchdog reset or a BOOTSEL reset. This page describes the code.

See also [LOGGING.md](LOGGING.md) for the log lines of the volume adjustment.
