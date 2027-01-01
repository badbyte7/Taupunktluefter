# Taupunktlüfter

Dew point controlled cellar fan on an Arduino Nano. Only `Taupunkt_Lueftung_3.00`
is developed here, the other sketches are the originals of the Make magazine.

## Goal

Keep the cellar dry although moisture enters constantly. So use every chance to
ventilate, but never bring moisture in.

## Decisions

Do not change these without asking:

- **No humidity limit inside.** Stopping at e.g. 55% would waste ventilation time,
  which is needed as a buffer for humid weather.
- **Dew point limits stay at 3°C (on) and 1°C (off).** Higher limits cost
  ventilation time. If the log shows that the inside dew point does not drop at
  small differences, raise `SWITCH_OFF_LIMIT` first, e.g. to 2.0.
- **The hold time also applies below the minimum temperatures.** Switching off
  immediately has no real benefit, the cellar hardly cools down in 10 minutes.
- **`TEMP_HYSTERESE` applies to both minimum temperatures**, so the fan does not
  switch every 10 minutes close to a limit.

## Sensors

- The corrections belong to the sensors of this device. Do not reset them.
- `CORRECTION_H_O` is -16.0: Compared with the official weather station over a
  day, the offset was always the same. It was already there at installation, so
  it is no drift.
- Sensor O ends at 99.9% raw, which is about 84% real humidity. Above that the
  real value is unknown. From `SATURATION_H_O` on, 100% is assumed, so the fan
  rather stays off.
- Compare relative humidity with other devices only at the same temperature,
  otherwise compare dew points.
- For a new calibration use raw values. Wet table salt in a closed box gives
  about 75%, magnesium chloride about 33%.
- More accuracy outside above 84% needs a new sensor, e.g. SHT31 or SHT45.
- `IS_SENSOR_RESET_ENABLED` needs VCC of both sensors on `DHT_POWER_PIN`.

## Hardware and limits

- The code uses a DS1302 (pins 7, 8, 9). The schematic shows a DS1307 on I2C.
- The mode switch (off/auto/on) overrides pin 6 in hardware. The code does not
  notice it, so display and log show the state of the automatic only.
- The watchdog triggers after 8s. Call `wdt_reset()` around long delays.
- Flash is at 93%, about 540 bytes of RAM are left. Use `F()` for strings and
  check the size after each change.

## Build

```sh
arduino-cli compile -b arduino:avr:nano Taupunkt_Lueftung_3.00
```

Libraries: DHT sensor library, LiquidCrystal I2C, Ds1302, SD.

## Tests

```sh
tests/run.py
```

Builds the real sketch with faked hardware (`tests/fakes`) on the PC, needs only
`g++` and Python. Run it after each change and add a test for each fixed bug.
`int` has 32 bit there instead of 16, so overflows of plain `int` are not found.

## Commits

One commit per change. Short English subject, the body explains the reason.
