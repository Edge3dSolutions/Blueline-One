# BlueLine One

**Open-source automotive gauge | ESP32-S3 · Round AMOLED · BLE OBD-II**

BlueLine One is a DIY automotive gauge developed by Edge 3D Solutions. It combines a 1.75-inch round AMOLED touchscreen with a compatible Bluetooth Low Energy (BLE) OBD-II adapter to display live vehicle data in a customizable interface.

> **Version: `2027.01.04`** — Title and number colors for each gauge, a new color slider and matching titles on every screen. Developed primarily for the Mazda MX-5 ND. Compatibility with other vehicles and adapters varies.

## What's New in 2027.01.04

- Each gauge can have its own title color (**Settings → SCREENS → TITLE**). Titles are cyan by default and no longer follow the ring color.
- Number colors can be chosen for the All-In-One (AIO), RPM, Speed, TPS, Airflow, MPG and Pedals gauges (**Settings → SCREENS → NUMBERS**). They are white by default.
- New color slider for rings, titles and numbers, with White on all three and Synthwave for rings. **PREV/NEXT** move along the slider in small steps; hold to keep moving.
- The ring on/off switch is now on the ring color page, and the **COLOR** button is now called **RING**.
- All gauge and settings titles are the same size. Fuel and Pedals titles sit at the same height as the other gauges.
- The fuel bar sits lower on the Fuel screen.
- TPMS pressures are green, yellow or red, matching the line under each one, and sit closer to that line.
- The Speed number is white and MPH/KPH is cyan by default.
- The Airflow number no longer changes color with the reading.
- On the first start, Fuel and Pedals rings still on the default cyan take Intake Air's ring color and on/off setting, once.

## What's New in 2027.01.03

- New Pedals screen with clutch, brake and accelerator bars (Mazda-specific, experimental).
- The Fuel screen shows the fuel left as well as the range, in MI / GAL, MI / L or KM / L (**Settings → UNITS → FUEL SCREEN**). The temporary raw ECU value is gone.
- While listening to the car's CAN broadcast, the firmware asks the adapter for a faster Bluetooth link (7.5–15 ms instead of 30–50 ms). Adapters that refuse stay at the normal speed.
- Fixed a screen freeze when text contained a character missing from some fonts.
- Larger TPMS title, matching the other gauge screens, and a slightly smaller AIO speed number.
- Requires ESP32 board package 4.0.0 or newer.

## What's New in 2027.01.02

- High-speed reception of Mazda CAN ID `0x202` on the All-In-One (AIO), RPM and Speed gauges, reducing repeated OBD-II requests.
- Redesigned AIO gauge displaying vehicle speed, numerical RPM, accelerator pedal position and RPM shift lights. Intake air temperature remains available on its own screen.
- Smooth RPM shift-light animation: paired dots illuminate from both ends of the arc toward the top, with the leading pair progressively fading in.
- Progressive accelerator pedal and throttle position bar animations.
- In-place updates of RPM and AIO gauge objects, avoiding unnecessary full-screen redraws.
- LVGL refresh period reduced to 16 ms, targeting approximately 60 FPS.
- Dedicated Night Settings page with adjustable brightness and a live preview.
- Double-tap switching between Day and Night, without periodic CAN monitoring for automatic brightness.
- Improved CAN diagnostics, including direct diagnostic requests and exact CAN ID filtering.
- Firmware reorganized into 11 Arduino source tabs for easier development and maintenance.

**Performance comes first:** automatic tail-light-based brightness from the preceding development branch has been shelved to avoid interrupting normal CAN/OBD communication. Manual Day/Night switching provides a simple alternative without additional vehicle-data queries.

## Preview

<!-- Add current gauge photos, screenshots or a demo GIF under assets/ and link them here. -->

## Gauge Screens

| Screen | Data displayed |
|---|---|
| All-In-One (4-in-1) | Speed, RPM, accelerator pedal position (or TPS in request fallback), RPM shift-light arc |
| RPM | Numerical engine RPM and progressively illuminated shift-light arc |
| Speed | Vehicle speed in MPH or km/h |
| TPS | Actual throttle body position (%) |
| Intake Air | Intake air temperature (°F or °C) |
| Coolant | Engine coolant temperature (°F or °C) |
| Battery | Voltage and color-coded, battery-type-specific level bars |
| TPMS | Four individual tire pressures (PSI, kPa or bar; Mazda-specific) |
| Airflow | Mass airflow (g/s) or estimated volumetric airflow (L/s) |
| MPG | Instant and estimated average fuel economy (MPG or L/100 km) |
| Fuel | Remaining fuel in gallons or liters and estimated driving range |
| Pedals | Clutch (pressed or not), brake pressure and accelerator bars; Mazda-specific, experimental |

The table follows the default swipe order. Settings follows the last enabled gauge, then the rotation returns to the first enabled gauge. Individual gauges can be hidden; Settings cannot be hidden.

### All-In-One: accelerator pedal vs. TPS

Accelerator pedal position and throttle body position are distinct measurements. The pedal indicates the driver's accelerator input; TPS indicates the throttle plate's position. They do not necessarily match on an electronic-throttle vehicle.

- When listening to `0x202`, AIO displays **PEDAL %** from the CAN broadcast.
- When the adapter or vehicle cannot supply the broadcast, AIO falls back to standard diagnostic requests and displays **TPS %** instead.
- The dedicated TPS gauge continues to display throttle body position using OBD-II PID `0111`.

## Performance and Firmware Architecture

BlueLine One uses a dual-core FreeRTOS architecture:

| ESP32-S3 core | Responsibility |
|---|---|
| Core 0 | OBD-II polling, CAN broadcast reception, TPMS/fuel diagnostics, diagnostic sniffer |
| Core 1 | LVGL rendering, touch, hardware buttons, brightness, settings and BLE connection management |

Adapter access is coordinated to avoid competing requests. The RPM and AIO pages retain LVGL objects and update only changed values, dots and bar segments. Other gauge content is generally rebuilt at a minimum 100 ms redraw interval, and the Speed page avoids unnecessary redraws when the displayed number is unchanged. Touch interaction can defer live-data redraws.

### High-speed CAN data

On the AIO, RPM and Speed screens, the firmware listens to Mazda's regular CAN `0x202` broadcast rather than continuously requesting individual RPM and speed PIDs. The adapter uses a receive filter for `0x202` and monitor mode. Normal OBD requests resume when leaving these screens.

The firmware falls back to conventional OBD-II requests when compatible broadcast data cannot be received. Repeated failures can disable broadcast monitoring until the next adapter connection. Other screens use their normal diagnostic requests.

| Timing | Description |
|---|---|
| 16 ms | Configured LVGL refresh period (~62.5 Hz timer; approximately 60 FPS target) |
| ~10 ms | `0x202` frame interval measured on one ND2 (~100 frames/s) |
| 100 ms | Minimum interval for ordinary full-page live-data redraws; in-place updates are exempt |

Fast updates of around 15 ms have been reported by the contributor. Actual CAN reception rate, rendering frame rate and end-to-end latency are separate measurements and depend on the vehicle, adapter, BLE link and rendering workload. A sustained 60 FPS display rate is not yet independently benchmarked.

## Hardware

- [Waveshare ESP32-S3 Touch AMOLED 1.75-inch](https://www.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75) development board
- 466 × 466 round AMOLED, CO5300 display controller, QSPI interface
- CST92xx touch controller and AXP2101 power-management controller
- 16 MB flash and 8 MB PSRAM
- Compatible BLE OBD-II adapter (LELink² used for development)
- Data-capable USB-C cable for programming, appropriate USB power source for operation
- Optional 3D-printed enclosure or mount

## Vehicle and Adapter Compatibility

Primary development configuration:

- 2019 Mazda MX-5 Miata ND2 (manual transmission)
- LELink² BLE OBD-II adapter

The current firmware has been compiled, uploaded and its screen navigation tested on the Waveshare hardware. High-speed CAN behavior and vehicle-specific signals should be validated on each vehicle. Standard OBD-II gauges may work on other vehicles through the request fallback, but universal compatibility is not guaranteed.

BLE connection detection attempts the FFE0, FFF0, 18F0 and Nordic UART GATT profiles and verifies adapter communication using `ATI`. Compatible ELM-style commands and CAN filtering are needed for the high-speed broadcast path. Bluetooth Classic-only and Wi-Fi-only adapters are not supported by this BLE connection path.

## Required Software

- Arduino IDE
- ESP32 board package by Espressif Systems **4.0.0 or newer** (3.x no longer compiles this code)
- LVGL **9.x**
- GFX Library for Arduino (Arduino_GFX), build-checked with 1.7.0
- SensorLib, build-checked with 0.5.2
- XPowersLib, build-checked with 0.3.3

Install the board package through Boards Manager and the libraries through Library Manager. BLE, Wire, Preferences and FreeRTOS are supplied by the ESP32 board package; do not install a separate legacy ESP32 BLE library as a substitute.

Keep the supplied `lv_conf.h`, `pin_config.h`, custom fonts and generated image assets with the project. Ensure the installed LVGL library uses the compatible configuration. Exact library versions can affect build compatibility.

## Arduino IDE Configuration

The following settings were successfully used to compile and upload the modular firmware in December 2026.

| Arduino IDE setting | Tested value |
|---|---|
| Board | **Waveshare ESP32-S3-Touch-AMOLED-1.8** |
| USB CDC On Boot | **Enabled** |
| CPU Frequency | 240MHz (WiFi) |
| Core Debug Level | None |
| USB DFU On Boot | Disabled |
| Erase All Flash Before Sketch Upload | Disabled |
| Events Run On | Core 1 |
| Flash Mode | QIO 80MHz |
| Arduino Runs On | Core 1 |
| USB Firmware MSC On Boot | Disabled |
| Partition Scheme | **Huge APP (3MB No OTA/1MB SPIFFS)** |
| PSRAM | Disabled |
| Upload Mode | UART0 / Hardware CDC |
| Upload Speed | 921600 |
| USB Mode | Hardware CDC and JTAG |
| Port | Select the connected board's serial port |

**Board selection note:** the physical BlueLine One display is the 1.75-inch model. The Waveshare 1.8-inch board profile is a tested build configuration, not a claim that the two boards are hardware-identical. The project's `pin_config.h` specifies the actual 466 × 466 display and touch pins.

An alternative is **ESP32S3 Dev Module** (not `ESP32 Dev Module`), which also compiled successfully during development. For the generic S3 profile, use 16 MB flash, the Huge APP (3MB No OTA/1MB SPIFFS) partition scheme, PSRAM disabled, USB CDC On Boot enabled, 240 MHz CPU and Arduino on Core 1. Upload speed can be reduced to 460800 if needed.

The Huge APP (3MB No OTA/1MB SPIFFS) partition scheme provides 3 MiB of application storage and does not support standard dual-partition OTA updates. USB CDC On Boot sends Serial Monitor output over the USB-C cable, so keep it enabled when using the diagnostic tools. The board has PSRAM, but the firmware does not use it.

## Project Structure

```text
Blueline_One/
├── Blueline_One.ino             # Includes, globals and shared definitions
├── 01_lvgl_helpers.ino          # LVGL drawing and UI helpers
├── 02_rings_shift.ino           # Ring colors, RPM shift lights and animation
├── 03_gauges.ino                # Gauge layouts and live updates
├── 04_brightness_ble.ino        # Day/Night brightness and BLE management
├── 05_obd.ino                   # OBD commands, parsing and polling
├── 06_can_sniff_poll_task.ino    # CAN monitoring, sniffer and Core 0 task
├── 07_menus_settings.ino        # Settings and configuration pages
├── 08_navigation_prefs.ino      # Screen navigation and saved preferences
├── 09_touch.ino                 # Touch input and gesture handling
├── 10_setup_loop.ino            # Startup, hardware setup and main UI loop
├── pin_config.h
├── lv_conf.h
├── README.md
├── LICENSE
├── assets/
│   └── splash.png
└── src/
    ├── Fonts/
    │   ├── Xolonium_digits112.c
    │   ├── Xolonium_digits124.c
    │   ├── Xolonium_digits134.c
    │   ├── Xolonium_digits140.c
    │   ├── Xolonium_pn4D18pt7b.c
    │   ├── Xolonium_pn4D24pt7b.c
    │   ├── Xolonium_pn4D32pt7b.c
    │   ├── Xolonium_pn4D48pt7b.c
    │   ├── Xolonium_pn4D60pt7b.c
    │   └── Xolonium_pn4D72pt7b.c
    └── Images/
        └── splash_image.c
```

The Arduino IDE combines the primary sketch and numbered tabs in filename order. **Keep all 11 `.ino` files together.** Shared declarations belong in the primary sketch or must appear before their use. Do not leave an older complete `.ino` version in this directory: Arduino will also compile it, causing duplicate definitions.

The generated font and image C files in `src/` are required. Existing repository development tools (`tools/`, if present) can be retained but are not required to compile this release. Third-party fonts and artwork are subject to their respective licenses.

## Installation

1. Download the complete repository or release source ZIP from GitHub.
2. Extract the files into a folder named `Blueline_One` (matching `Blueline_One.ino`).
3. Open `Blueline_One.ino` in Arduino IDE. The numbered source files should appear as additional tabs.
4. Install the required board package and libraries.
5. Apply the tested board settings, especially the ESP32-S3 board selection, partition scheme and USB CDC On Boot.
6. Connect the display with a data-capable USB-C cable and select the available serial port.
7. Click Verify, then Upload. Allow the board to restart and complete startup.
8. Configure the BLE adapter and display through Settings.

When updating from an older single-file release, use a clean sketch folder and copy the entire new project rather than dropping new tabs next to the old firmware. Keep the previous working version separately.

## BLE OBD-II Setup

1. With the vehicle safely parked, insert the BLE OBD-II adapter and turn the ignition on.
2. Power on BlueLine One.
3. Swipe horizontally to Settings and select **BLE**.
4. Select **SCAN**, choose the desired adapter and allow the connection and OBD initialization to complete.
5. Return to the gauge rotation to view live data.

A saved adapter can be used for boot-time reconnection or selected through **RECONNECT**. Use **FORGET** to remove its saved information. Demo mode can preview the gauges without a vehicle connection.

## Touch Controls and Navigation

| Gesture / action | Function |
|---|---|
| Swipe left/right | Move through the enabled gauges and Settings |
| Swipe up/down on gauge | No navigation action |
| Double-tap a gauge screen | Toggle Day / Night brightness |
| Long-press MPG value area | Reset saved trip fuel-economy average |
| Hold PWR and BOOT together | Toggle 0° / 180° display orientation |
| Settings | Configure the display and connection |

Double-tap brightness changes apply globally but are intentionally not triggered by taps on Settings pages, where rapid button presses may be needed.

### Settings Menu

| Menu | Function |
|---|---|
| BLE | Scan, connect, reconnect or forget a BLE adapter |
| SHIFT | Configure RPM shift-light start and shift RPM |
| SCREENS | Show/hide gauges and set ring, title and number colors for each gauge |
| BATTERY | Select Lead Acid, AGM or LiFePO4 voltage thresholds |
| ROTATE | Toggle display orientation |
| UNITS | Select measurement units |
| LATENCY | Display average OBD command round-trip time or CAN frame interval |
| DEMO | Preview simulated values without a vehicle connection |
| NIGHT | Adjust the nighttime display brightness |

Most user settings are saved using ESP32 Preferences. Demo mode is temporary and is disabled when BLE connects.

### Day / Night Brightness

Double-tap any gauge to toggle between:

| Mode | Brightness |
|---|---|
| **Day** | Full brightness (255/255) |
| **Night** | User-selected percentage of full brightness |

To customize Night mode, open **Settings → NIGHT**. Tap **DIMMER (-)** or **BRIGHTER (+)** to adjust between 10% and 100% in 10-percentage-point steps. The default is 40%. The page previews the selected brightness immediately and saves changes automatically. Select **BACK** to return to Settings.

The chosen Night percentage is retained after power cycles; the firmware starts in Day mode each time. The RPM shift alert temporarily uses full brightness, including in Night mode.

Automatic brightness is not included in this version. There are no additional lighting-state CAN requests when switching between Day and Night.

### RPM Shift Lights

Go to **Settings → SHIFT**. Set the RPM at which shift lights begin and the desired shift RPM. Defaults are 4,500 RPM and 6,500 RPM respectively. Use **NEXT** to select a field and **LESS/MORE** to adjust by 50 RPM per tap or 250 RPM per hold-repeat. Select **SAVE** to store changes.

As RPM rises, paired shift-light dots illuminate progressively from both ends toward the top; the leading pair fades in gradually. At the configured shift RPM, the RPM and AIO screens display a prominent red shift alert. Select thresholds appropriate for your vehicle.

### Gauge Visibility and Colors

Open **Settings → SCREENS** and swipe horizontally to select a gauge. Each gauge has its own settings:

| Button | Function |
|---|---|
| SHOW / HIDE | Include the gauge in the swipe rotation or leave it out |
| RING | Turn the ring on or off and choose its color |
| TITLE | Choose the title color. On Speed, MPH/KPH follows it. Not available for AIO, which has no title. |
| NUMBERS | Choose the number color for AIO, RPM, Speed, TPS, Airflow, MPG (instant value) and Pedals |

**NUMBERS** is unavailable for Coolant, Intake Air, Battery, TPMS and Fuel, because their numbers change color with the reading. The MPG average also keeps its automatic color.

The three color pages share the same slider: all hues, then White, then Synthwave (rings only). Tap or drag the slider, or use **PREV/NEXT** to move in small steps; hold either button to keep moving. Select **OK** to save or **CANCEL** to discard edits. Turning the ring off retains its color for later use, and picking a color while the ring is off turns it on.

Settings pages always have cyan titles.

### Units

Open **Settings → UNITS**, select a measurement category and tap **CHANGE**.

| Category | Options |
|---|---|
| Speed | MPH / km/h |
| Temperature | °F / °C |
| Fuel economy | MPG / L/100 km |
| Tire pressure | PSI / kPa / bar |
| Airflow | g/s / L/s |
| Fuel screen (range and fuel left) | MI / GAL (US gallons); MI / L; KM / L |

### Latency Display

Enable **Settings → LATENCY** to show a timing indicator on the gauges while connected.

- In normal OBD request mode, the displayed time is the average request round-trip duration.
- In CAN broadcast mode, the displayed time is the average interval between received `0x202` frames.
- On the Pedals screen, the label shows the listening method and readings per second (see below).

These are different measurements. Neither represents the actual screen FPS or total sensor-to-display delay.

## Vehicle Data and Diagnostics

### Mazda CAN Broadcast: `0x202`

The current decoder expects an eight-byte payload. Byte indexes are zero-based; two-byte values below are unsigned, big-endian.

| Data | Payload bytes | Conversion |
|---|---|---|
| Engine RPM | 0–1 | Raw / 4 RPM |
| Vehicle speed | 2–3 | Raw / 100 km/h |
| Accelerator pedal position | 4–5 | Raw / 64 gives tenths of a percent |

The adapter filters for `0x202` and enters monitor mode using `ATCRA202` and `ATMA`. The firmware restores normal request operation when leaving the broadcast gauges. Unsupported or missing frames trigger the request fallback. These mappings are Mazda-specific, not standardized OBD-II PIDs.

### Mazda CAN Broadcasts: Pedals screen

Byte indexes are zero-based. The brake and clutch rows come from one owner's 2020/2021 ND2 tests and are not yet confirmed on other cars.

| Data | CAN ID | Conversion |
|---|---|---|
| Accelerator | `0x202` | Bytes 4–5, raw / 64 gives tenths of a percent |
| Brake pressure | `0x078` | 12 bits: low half of byte 3, then byte 4; 156 = 0 %, 412 = 100 % |
| Clutch | `0x050` | Byte 3: 2 = pressed, 1 = released |

While this screen is shown, the firmware tries these ways to listen, best first:

| Letter | Way | Commands |
|---|---|---|
| L | All three IDs, exact list (STN adapters) | `STFAP`, `STM` |
| M | All three IDs through a mask | `ATCM585`, `ATCF000` |
| P | Brake and clutch together, then accelerator | `ATCM7D7`, `ATCF050`, `ATCRA202` |
| T | One ID at a time, the slowest | `ATCRA` |

With **LATENCY** on, the screen shows the way in use with readings per second for clutch / brake / gas, and below it why better ways were given up: `R` refused by the adapter, `O` too much traffic, `X` a pedal did not arrive, `N` nothing arrived. `LR MR` means the adapter refused both L and M. Like the other broadcast screens, this one asks for a faster Bluetooth link, which stays on until the link drops.

### Standard OBD-II Commands

| Measurement | Command |
|---|---|
| Adapter voltage | `ATRV` |
| Control-module voltage fallback | `0142` |
| Engine RPM | `010C` |
| Vehicle speed | `010D` |
| Throttle body position (TPS) | `0111` |
| Intake air temperature | `010F` |
| Engine coolant temperature | `0105` |
| Mass airflow (MAF) | `0110` |
| Fuel-level fallback | `012F` |

### Mazda-Specific Diagnostic Requests

The firmware uses CAN request header `0x720` for the following manufacturer-specific UDS data identifiers, expecting replies from `0x728`.

| Measurement | Request |
|---|---|
| Front-left tire pressure | `222A05` |
| Front-right tire pressure | `222A07` |
| Rear-left tire pressure | `222A06` |
| Rear-right tire pressure | `222A08` |
| Fuel level | `2261B1` |

The Fuel screen tries Mazda-specific fuel data first and falls back to standard PID `012F` after repeated failures. The firmware assumes a 45 L tank and includes a configurable fuel-bar calibration table and a 5.6 L reserve reference. The amount left is shown in US gallons or liters (**Settings → UNITS → FUEL SCREEN**); raw readings are logged to the Serial Monitor for calibration. Some calibration points are estimates and require further vehicle testing.

Instant and average fuel economy are estimated from speed and MAF. Estimated range uses remaining fuel and the saved average fuel economy. These calculations are not factory-calibrated measurements.

### Serial Monitor CAN Sniffer

With the vehicle safely parked and BLE connected, open a working serial console at `115200` baud with Newline or Both NL & CR selected. The sniffer is intended for development and diagnosis, not for use while driving.

```text
sniff <seconds> <label> [id=<CAN ID>]
```

Examples:

```text
sniff 10 baseline
sniff 10 engine_data id=202
sniff 10 lighting id=09A
```

Capture duration is limited to 1–60 seconds. Filters must be one exact three-digit hexadecimal 11-bit ID (`000`–`7FF`); wildcard filters are not supported in this version. The output summarizes observed CAN IDs, counts, payload bytes and changes. Filtered captures also report observed byte values.

The firmware also supports direct diagnostic queries through the serial console, for example:

```text
obd 010C
obd 010D
obd ATRV
```

Use read-only diagnostic requests when testing. Normal polling/broadcast listening is temporarily interrupted during manual diagnostic captures or queries, then restored. Gauge values may pause. BLE bandwidth and adapter buffering limit capture completeness; the sniffer is not a lossless CAN logger. Capturing `0x09A` is a diagnostic option only, not automatic brightness functionality.

## Troubleshooting

| Issue | Suggested action |
|---|---|
| `BLEDevice.h: No such file or directory` | An older copy of this firmware is being built with board package 4.0.0 or newer, which removed that header. Use the current source. |
| `BLE.h: No such file or directory` | Update the ESP32 board package to 4.0.0 or newer and select a compatible ESP32-S3 board. |
| `multiple definition of splash_image` | Delete `splash_image.c` from the main sketch folder. The copy in `src/Images/` is the one to keep. |
| `QSPI_D0` errors in SensorLib / `SensorBHI260AP.hpp` | Check board selection. The Waveshare 1.91-inch profile produced a macro-name collision with SensorLib during development. Use the tested 1.8-inch profile or the generic ESP32S3 Dev Module. |
| `dram0_0_seg` overflow / DRAM does not fit | Confirm the board is ESP32-S3, not the original ESP32 Dev Module, before changing buffer sizes. |
| Sketch too big / text section exceeds available space | Select the Huge APP (3MB No OTA/1MB SPIFFS) partition scheme, or another with at least 3 MB for the app. |
| Redefinition of `setup()`, `loop()` or other symbols | Remove older complete sketches from the active folder; retain all 11 current modular tabs. |
| Missing fonts / splash linker errors | Ensure the full `src/Fonts/` and `src/Images/` directories are present. |
| `XPowersLib.h` or touch library missing | Install XPowersLib and SensorLib; check library versions. |
| USB serial port busy or missing | Close Serial Monitor/Plotter, reconnect the board and reselect its port. Try a lower upload speed if needed. |
| Serial Monitor has no output | Check USB CDC On Boot and the USB/UART connection used for diagnostics. USB CDC On Boot must be enabled for output over USB-C. |
| Touch or navigation unresponsive immediately after startup | Allow startup and BLE initialization to complete; test again before changing refresh timing. |
| Live gauges missing data | Check ignition, adapter connection, supported PIDs and CAN compatibility. Try Demo mode to isolate UI issues. |

If duplicate libraries are installed, move unused copies entirely outside the Arduino libraries directory, restart Arduino IDE and rebuild.

## Known Limitations

- High-speed broadcast mode relies on Mazda-specific `0x202` data and compatible adapter monitor/filter commands.
- CAN broadcast monitoring and standard OBD querying share the same adapter connection; they are not simultaneous in this implementation.
- Actual rendering FPS and latency are workload-dependent; 60 FPS is a target, not a verified sustained benchmark.
- TPMS and fuel calibration remain vehicle-dependent. Battery bars are voltage estimates, not a calibrated state of charge.
- Automatic brightness is intentionally not active in this version. Day/Night switching is manual.
- The Chronograph is not included in the current firmware.
- OTA firmware updates are not implemented in this build.

## Roadmap

- Measure and optimize real-world frame rate, CAN reception and gauge latency.
- Improve Mazda-specific CAN signal support and validate additional vehicles and adapters.
- Refine TPMS, fuel-level calibration, fuel economy and estimated driving range.
- Explore faster diagnostic polling, gear detection, oil temperature and ethanol-content support.
- Expand gauge customization, mounting options and documentation.
- Revisit automatic brightness only if it can be implemented without compromising live-data acquisition or responsiveness.
- Explore OTA updates with a suitable partition layout.

## Version History

| Version | Summary |
|---|---|
| **2027.01.04** | Title and number colors for each gauge, color slider with White and Synthwave, matching titles, lower fuel bar, TPMS warning colors |
| 2027.01.03 | Pedals screen, fuel left and FUEL SCREEN units, faster Bluetooth link, font freeze fix, ESP32 board package 4.0.0 |
| 2027.01.02 | Modular firmware, high-speed `0x202` reception, redesigned AIO, smoother animations and adjustable manual Day/Night brightness |
| 2027.01.01 / v156.1 development baseline | Tail-light-based automatic brightness using `0x09A`, with Medium, Bright and Auto modes |
| v155 development baseline | Community-contributed dual-core firmware, updated settings, fuel gauge and CAN sniffer |
| v154 and earlier | Original single-file firmware development and experimental features |

The earlier automatic-brightness implementation is part of the project's development history and is not enabled in the current firmware.

## Contributing

Bug reports, vehicle compatibility feedback, CAN captures, UI improvements and code contributions are welcome. When opening an issue, include the firmware version or commit, vehicle year/make/model, adapter model, board settings, ESP32 package and library versions, relevant logs, and steps to reproduce the issue. Please remove personal identifiers from diagnostic logs before sharing.

### Acknowledgments

Special thanks to **Ricky ([u/rickypr](https://www.reddit.com/user/rickypr/))** for his substantial firmware contributions, including the dual-core architecture, high-speed CAN broadcast monitoring, redesigned gauges, progressive animations, adjustable nighttime brightness, diagnostic tools and modular source organization.

BlueLine One is developed by **Edge 3D Solutions**, with community contributions and testing.

## Disclaimer

BlueLine One is an experimental DIY automotive display, not a safety-certified instrument. Use it at your own risk. Do not rely on it for critical warnings or as a replacement for factory instrumentation. Configure and test it only while safely parked. Mount it securely without obstructing the driver's view or interfering with airbags, and use appropriate electrical power and installation practices.

## License

BlueLine One is released under the MIT License. See [LICENSE](LICENSE) for details. Third-party libraries, fonts, artwork, trademarks and hardware remain subject to their respective licenses and ownership. Retain required notices and verify redistribution permissions for contributed material.
