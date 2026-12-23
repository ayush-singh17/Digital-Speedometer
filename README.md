# Digital Speedometer

An Embedded Systems Lab group project built around the LPC1768 microcontroller. The firmware lets a user choose a stepper motor speed from a keypad, displays the selected speed on a 16×2 LCD, and lights warning LEDs at higher selected speeds.

> The displayed RPM is the commanded speed preset. This implementation does not use a separate sensor to measure actual shaft speed.

## Features

- Selects motor speed using keys **0–4** on a 4×4 keypad.
- Drives a four-phase stepper sequence from a Timer0 interrupt.
- Shows the selected RPM on a 16×2 LCD.
- Turns on warning LEDs at selected speeds of **10 RPM or higher**.
- Uses Timer1 for microsecond delays required by the LCD interface.

## Speed presets

| Key | Selected speed |
| --- | ---: |
| 0 | Stop |
| 1 | 2 RPM |
| 2 | 4 RPM |
| 3 | 10 RPM |
| 4 | 14 RPM |

The delay values are in `Digital_Speedometer_LPC1768.c`. They may need calibration for the particular motor, driver, and stepping mode.

## Hardware

- LPC1768 development board
- Stepper motor and a suitable motor driver
- 16×2 LCD
- 4×4 matrix keypad
- Warning LEDs with current-limiting resistors
- FRC and jumper cables

**Do not connect the stepper motor coils directly to LPC1768 GPIO pins.** Connect the motor through a driver, power it according to the motor and driver specifications, and connect the driver ground to the LPC1768 ground.

## Firmware pin mapping

| Function | LPC1768 pin(s) |
| --- | --- |
| Stepper driver inputs | P0.4–P0.7 |
| LCD D4–D7 | P0.23–P0.26 |
| LCD RS | P0.27 |
| LCD Enable | P0.28 |
| Keypad rows | P0.15–P0.18 |
| Keypad columns | P0.19–P0.22 |
| Warning LEDs | P1.23–P1.26 and P2.10–P2.13 |

**Check these connections against your board and circuit before wiring.** The report’s connection text swaps the LCD RS and Enable assignments compared with the firmware. It also mentions only keypad column P0.19, while the firmware scans four columns on P0.19–P0.22. The table above follows the C source.

## How it works

1. The program configures the LPC1768 GPIO pins and initializes the LCD and timers.
2. It scans the keypad rows and columns, then debounces a detected key.
3. Keys 1–4 update the selected speed and the Timer0 interval. Key 0 stops the motor.
4. On each Timer0 interrupt, the program advances to the next motor phase.
5. The LCD updates when the selected RPM changes. The warning LEDs turn on at 10 RPM and 14 RPM.

## Build and flash

1. Create an LPC1768 project in a compatible embedded C IDE/toolchain.
2. Include the LPC17xx CMSIS device header, startup code, and system initialization files required by your board project.
3. Add `Digital_Speedometer_LPC1768.c` to the project and build for the LPC1768.
4. Flash the resulting firmware to the board using its supported debugger/programmer.
5. Confirm the board’s physical connector mapping matches the pin table above.

## Team

This was completed as a group project by:

- Adarsh Singh
- Keshav Krishna Singh
- Naman Kaushik
- Ayush Singh - primary implementation of the Embedded C code


