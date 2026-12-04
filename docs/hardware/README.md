# Hardware

Three parts and a power supply. The schematic is the source of truth for wiring; GPIO numbers live in [`main/config.h`](../../main/config.h).

![Schematic](schematic.svg)

## Bill of materials

| Ref | Part | Notes |
|-----|------|-------|
| U1 | ESP32 dev board (ESP32-WROOM-32, 2 MB flash or more) | Any DevKitC-style board with 5V and 3V3 pins |
| U2 | DHT11 temperature + humidity module, 3 pins | The breakout already has the data pull-up |
| M1 | SG90 micro servo (or MG90S) | 180°, 500–2500 µs pulse range |
| R1 | 10 kΩ resistor | Only for the bare 4-pin DHT11 |
| R2 | 330 Ω resistor | In series with the servo signal |
| C1 | 100 nF ceramic capacitor | Decoupling, close to the DHT11 |
| C2 | 470 µF electrolytic, 6.3 V or higher | Bulk, close to the servo plug |
| J1 | 5 V USB supply, 1 A or more | Powers the board and the servo |

## Connections

| From | To | Net |
|------|----|-----|
| J1 VBUS | U1 5V, M1 V+ (red), C2 + | +5V |
| U1 3V3 | U2 VCC, R1, C1 | +3V3 |
| U1 GPIO27 | U2 DATA, R1 | DHT_DATA |
| U1 GPIO26 | R2 → M1 PWM (orange) | SERVO_PWM |
| J1 GND | U1 GND, U2 GND, M1 GND (brown), C1, C2 − | GND |

## Why it is wired this way

- **The servo runs from 5 V, not 3V3.** The board's 3.3 V regulator also feeds the Wi-Fi radio. An SG90 can pull around 650 mA when it stalls against the knob's end stop, and taking that from the regulator would brown out the ESP32 mid-transmission.
- **One ground.** The servo's PWM is referenced to the ESP32's ground, so the servo ground has to come back to the same point.
- **3.3 V logic is enough for the servo.** The SG90 reads anything above about 2.5 V as high, so there is no level shifter. R2 only limits current into GPIO26 if the servo browns out or a lead shorts.
- **C2 sits at the servo, not at the board.** The servo's start-up current spikes come from where the motor is. A capacitor at the other end of the wire would not catch them.
- **The servo is not powered while idle.** The firmware ramps the pulse 20 µs per 20 ms period, holds the target for 1.5 s, then stops the PWM signal. The knob's own friction holds the position, so the servo does not buzz or draw current while it waits.

## Mechanics

The SG90 sits on the axis of the heater's thermostat knob, with its horn bonded to the knob, and a bracket fixed to the casing stops the servo body from turning. Mount it so the 180° of servo travel covers the knob's MIN to MAX arc, and keep the servo from being forced past the knob's end stops.

The knob's range rarely matches the servo's full 500–2500 µs. To calibrate:

1. Turn the knob by hand to MIN, then send pulses until the horn lines up:
   ```sh
   curl -X POST 'http://boiler-maldito.local/boiler?us=700'
   ```
2. Do the same at MAX.
3. Put both values in `SERVO_US_AT_MIN` and `SERVO_US_AT_MAX` in `main/config.h`. The dashboard's 0–100 % then maps onto exactly that arc.

## Mains safety

Everything on this page is 5 V and below. The servo turns the knob from the outside, the same way a hand would. Nothing is wired into the heater, and the casing stays closed.
