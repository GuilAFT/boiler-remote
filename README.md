<div align="center">

# boiler-maldito

**An ESP32 that turns a dumb water heater's knob from your phone and logs the room's temperature and humidity.**

[![build](https://github.com/GuilAFT/boiler-maldito/actions/workflows/build.yml/badge.svg)](https://github.com/GuilAFT/boiler-maldito/actions/workflows/build.yml)
![ESP-IDF 6.1](https://img.shields.io/badge/ESP--IDF-6.1-e7352c)
![C](https://img.shields.io/badge/firmware-C-555)
![no dependencies](https://img.shields.io/badge/dashboard-zero%20dependencies-2ea44f)
[![MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

<img src="docs/img/boiler.jpg" width="560" alt="The water heater with the servo mounted on its thermostat knob and the ESP32 and DHT11 on the side">

</div>

The heater ("boiler" in Portuguese) has a mechanical thermostat knob and no smarts. A micro servo now sits on that knob, a DHT11 hangs on the side, and an ESP32 serves a dashboard on the home network. Nothing is wired into the heater: the servo turns the knob from the outside, the way a hand would.

## The dashboard

<table>
<tr>
<td width="68%"><img src="docs/img/dashboard-light.png" alt="Dashboard in light mode"></td>
<td><img src="docs/img/dial.gif" alt="Dragging the dial: the servo follows"></td>
</tr>
<tr>
<td><img src="docs/img/dashboard-dark.png" alt="Dashboard in dark mode"></td>
<td><img src="docs/img/dashboard-mobile.png" alt="Dashboard on a phone"></td>
</tr>
</table>

- **Dial** to set the knob: drag it, use the presets or the arrow keys. It shows *turning…* while the servo moves.
- **Live temperature and humidity**, with min and max for the selected range.
- **Charts** for 6 h, 24 h, 3 days or everything stored (10 days). Hovering one chart moves the crosshair on both.
- **CSV export** and a table view.
- **Light and dark mode** follow the system.
- **Works offline.** The page is one self-contained HTML file in flash, with no CDN, fonts or frameworks, so it still loads when the ESP32 is running its own access point and there is no internet.

## Highlights

The interesting parts are in the firmware, about 1,000 lines of C on ESP-IDF with no Arduino layer:

| | |
|---|---|
| **Non-blocking DHT11 driver** | The DHT11 talks in microsecond-wide pulses, and the usual drivers bit-bang it with interrupts off. [`dht11.c`](main/dht11.c) uses the **RMT peripheral** to capture the whole 40-bit frame in hardware at 1 µs resolution. An `esp_timer` holds the 18 ms start signal, and the result comes back through a callback, so the CPU never busy-waits. |
| **History that survives crashes** | 2,880 readings (10 days at one per 5 min) live in **RTC memory** (`RTC_NOINIT_ATTR`, about 5.8 KB). They survive panics and watchdog resets, and are cleared only by a power-on reset. Readings sit in a ring of fixed time slots, and missed slots are filled in as gaps, so the timeline stays aligned after a hiccup. See [`history.c`](main/history.c). |
| **Gentle, safe servo** | LEDC PWM at 50 Hz with 14-bit resolution. The pulse ramps 20 µs per period instead of jumping, and is **cut 1.5 s after the target is reached**, so the servo does not buzz or draw current while it waits. The last position is kept in RTC memory. After a cold boot the firmware does **not move until someone picks a position**, so the knob never jumps unexpectedly. See [`servo.c`](main/servo.c). |
| **Low power** | Automatic light sleep with tickless idle and DFS (frequency drops to XTAL), plus Wi-Fi modem sleep. Any HTTP request keeps the radio fully awake for 30 s so the dashboard feels instant, and the servo holds a PM lock only while it moves. Wi-Fi NVS and PHY calibration storage are off, so nothing wears the flash. |
| **Wi-Fi that recovers** | Joins the home network and announces itself over **mDNS** as `boiler-maldito.local`. If it cannot join within 20 s it starts its **own WPA2 access point** (`192.168.4.1`), keeps retrying the home network every 60 s, and shuts the AP down once it joins. |
| **Streaming HTTP API** | `esp_http_server` with chunked responses. Ten days of JSON or CSV stream out through a 1 KB buffer instead of being built in RAM. |

## Architecture

```mermaid
flowchart LR
  subgraph ESP32["ESP32 · FreeRTOS"]
    direction TB
    main["app_main loop<br/>sleeps until next slot"]
    dht["dht11.c<br/>RMT RX + esp_timer"]
    hist[("history.c<br/>RTC ring buffer<br/>2880 slots")]
    servo["servo.c<br/>task + LEDC PWM"]
    http["server.c<br/>esp_http_server"]
    wifi["wifi.c<br/>STA ⇄ fallback AP<br/>mDNS, modem sleep"]
    main -- "every 5 min" --> dht
    dht -- "callback" --> main
    main -- "record" --> hist
    http -- "snapshot" --> hist
    http -- "set pos" --> servo
    http -- "stay awake 30 s" --> wifi
  end
  DHT11[DHT11] -. "1-wire pulses" .-> dht
  servo -. "50 Hz PWM" .-> SG90[SG90 servo] -. turns .-> Knob[thermostat knob]
  Browser["dashboard.html<br/>(embedded in flash)"] <-- "HTTP" --> http
```

## Hardware

ESP32 dev board, DHT11 module, SG90 micro servo, two resistors, two capacitors and a 5 V USB supply.

[![Schematic](docs/hardware/schematic.svg)](docs/hardware/README.md)

The [hardware page](docs/hardware/README.md) has the bill of materials, the connection table, why it is wired this way, and how to calibrate the servo to the knob.

## HTTP API

| Method | Path | Response |
|--------|------|----------|
| `GET` | `/` | The dashboard |
| `GET` | `/data.json` | `{interval_s, capacity, newest_age_s, temp[], hum[]}`, oldest first, `null` for failed readings |
| `GET` | `/data.csv` | `seconds_ago,temp_c,humidity_pct` |
| `GET` | `/boiler` | `{pos, us, moving}`. `pos` is `null` until a position has been set since power-on |
| `POST` | `/boiler?pos=0..100` | Turn the knob to a percentage of its calibrated range |
| `POST` | `/boiler?us=500..2500` | Send a raw pulse width, for calibration |

```sh
curl http://boiler-maldito.local/data.json
curl -X POST 'http://boiler-maldito.local/boiler?pos=75'
```

## Build and flash

You need [ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/get-started/).

```sh
cp main/wifi_secrets.h.example main/wifi_secrets.h   # your network name and password
idf.py set-target esp32
idf.py build flash monitor
```

Then open `http://boiler-maldito.local`. If the board cannot reach your network, join the `boiler-maldito` Wi-Fi network and open `http://192.168.4.1`.

Pins, the sample interval, the servo range and the fallback AP's name and password are all in [`main/config.h`](main/config.h).

### Working on the dashboard without hardware

[`tools/mock_device.py`](tools/mock_device.py) serves the real `dashboard.html` with the same API, simulated readings and a servo that takes time to move. It uses only the Python standard library.

```sh
python3 tools/mock_device.py   # http://localhost:8080
```

The screenshots above were taken against it.

## Layout

```
main/
  temp-monitor.c     app_main: init, then sample, sleep, repeat
  dht11.{c,h}        non-blocking DHT11 driver (RMT + esp_timer)
  history.{c,h}      10-day ring buffer in RTC memory
  servo.{c,h}        ramped LEDC servo control with a PM lock
  wifi.{c,h}         STA with AP fallback, mDNS, power save
  server.{c,h}       HTTP API, streamed JSON/CSV
  dashboard.html     the whole UI, embedded into the firmware
  config.h           pins and tunables
docs/hardware/       schematic, BOM, wiring notes
tools/               mock device for UI work
```

## Limitations and next steps

- **No authentication.** Anyone on the same network can turn the knob. That is fine on a home LAN, but it should not be exposed to the internet as it is. A token or pairing step would come next.
- **The DHT11 is coarse**: 1 °C and 1 % resolution, which is why the charts look stepped. An SHT31 or a DS18B20 probe on the tank's outlet pipe would measure the water itself.
- **The servo runs open-loop.** It assumes the knob is where it was told to go. A potentiometer or end-stop switch would close the loop.
- **History is lost on power loss.** Moving it to a flash partition, with wear levelling, would keep it across unplugs.
- **Wi-Fi credentials are compiled in.** SoftAP or BLE provisioning, plus OTA updates, would make it something you could hand to someone else.

## License

[MIT](LICENSE)
