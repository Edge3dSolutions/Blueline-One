# BlueLine One

BlueLine One is an open-source, DIY automotive gauge developed by Edge 3D Solutions. Built around the Waveshare ESP32-S3 1.75-inch round AMOLED display, it connects to a compatible Bluetooth Low Energy (BLE) OBD-II adapter to display live vehicle data in a customizable touch interface.

> **Development baseline: v155 — Community firmware update (December 2026).** This release adopts the community-contributed firmware as the foundation for future development. Vehicle compatibility and manufacturer-specific diagnostics remain experimental.

## Preview

<!-- Add current gauge screenshots or a demo GIF to assets/ and link them here. -->

## What's New in v155

- FreeRTOS dual-core architecture separating live OBD polling from display rendering and touch handling.
- Improved redraw pacing, reduced unnecessary ring redraws, and more responsive touch navigation.
- Redesigned gauge layouts, larger custom Xolonium numeric fonts, and a new startup splash screen.
- Dedicated Settings screen with gauge visibility, custom ring colors, units, battery type, shift-light configuration, rotation, BLE management, latency display, and demo mode.
- Fuel gauge with remaining fuel and estimated driving range.
- Configurable shift-light start and shift RPM, with a full-screen red shift alert.
- Integrated CAN bus diagnostic sniffer through the Arduino Serial Monitor.
- The Chronograph screen has been removed from this firmware baseline. Previous firmware versions remain part of the project's development history.

## Current Features

### All-In-One Gauge

The main 4-in-1 screen combines RPM shift lights, vehicle speed, throttle position, and intake air temperature.

### Gauge Screens

| Screen | Data displayed |
|---|---|
| All-In-One | RPM shift lights, speed, throttle, intake air temperature |
| RPM | Engine RPM and configurable shift-light arc |
| Speed | MPH or km/h |
| Throttle | Throttle position (%) |
| Intake Air | Intake air temperature (°F or °C) |
| Coolant | Engine coolant temperature (°F or °C) |
| Battery | Voltage, color-coded status and battery-type-specific level bars |
| TPMS | Individual tire pressures (PSI, kPa or bar; Mazda-specific) |
| Airflow | Mass airflow (g/s) or estimated volumetric airflow (L/s) |
| MPG | Instant and estimated average fuel economy (MPG or L/100 km) |
| Fuel | Remaining fuel (US gallons or liters) and estimated driving range |

Settings follows the last enabled gauge, then the rotation returns to the first enabled gauge. Individual gauges can be hidden in Settings; the Settings screen itself cannot be hidden.

### Display and Performance

- 466 × 466 round AMOLED interface using LVGL 9 and Arduino_GFX.
- Core 0 handles live OBD-II/TPMS polling; core 1 handles LVGL, touch, buttons, BLE connection management and settings.
- Mutex-protected access to the OBD link and receive buffer.
- Partial display rendering; live-data updates redraw gauge content without unnecessarily rebuilding the static ring layer.
- Normal live-data redraws are paced to a minimum 100 ms interval (up to approximately 10 updates per second); shift-alert transitions can update immediately.
- Redraws are deferred during touch interaction to improve responsiveness.
- Actual update rates depend on adapter response times, vehicle data availability and rendering workload. Sustained 60 FPS gauge rendering is not yet implemented.

## Hardware

- Waveshare ESP32-S3 Touch AMOLED 1.75-inch development board
- 466 × 466 resolution, CO5300 display controller, QSPI interface
- CST92xx touch controller and AXP2101 power-management controller
- 16 MB flash and OPI PSRAM configuration
- Compatible BLE OBD-II adapter (LELink² used in development)
- USB-C power source and optional 3D-printed mount or enclosure

## Vehicle Compatibility

Primary development and test vehicle:

- 2019 Mazda MX-5 Miata ND2, manual transmission
- LELink² BLE OBD-II adapter

Standard OBD-II gauges may work on other vehicles. Mazda-specific TPMS and fuel-level requests, the configured fuel-tank capacity, and BLE adapter compatibility must be validated before relying on readings from other vehicles.

The firmware attempts several BLE GATT profiles (FFE0, FFF0, 18F0 and Nordic UART) and verifies communication with an `ATI` command. Profile detection does not guarantee compatibility with every BLE adapter. Bluetooth Classic-only and Wi-Fi-only adapters are not supported by this BLE connection path.

## Required Software

- Arduino IDE
- ESP32 board package by Espressif Systems
- LVGL **9.x**
- GFX Library for Arduino (Arduino_GFX)
- SensorLib
- XPowersLib

Install the libraries through Arduino Library Manager. BLE, Wire, Preferences and FreeRTOS support are provided by the ESP32 board package. Do not install a separate legacy ESP32 BLE library to replace the bundled BLE implementation.

Keep the supplied `lv_conf.h`, custom fonts and compiled image assets with the sketch. Exact library versions may affect compatibility.

## Arduino IDE Board Settings

| Setting | Recommended value |
|---|---|
| Board | ESP32S3 Dev Module |
| CPU Frequency | 240 MHz (WiFi) |
| Flash Size | 16MB (128Mb) |
| Flash Frequency | 80 MHz |
| Flash Mode | QIO |
| Partition Scheme | Huge APP (3MB No OTA/1MB SPIFFS) |
| PSRAM | OPI PSRAM |
| USB CDC On Boot | Enabled |
| USB Mode | Hardware CDC and JTAG |
| Upload Speed | 460800 |
| Core Debug Level | None |
| Erase All Flash Before Sketch Upload | Disabled |

The default 1.25 MiB application partition is too small for this firmware. Huge APP provides a 3 MiB application partition but does not support standard dual-partition OTA updates. Menu labels may vary by ESP32 board-package version.

## Project Structure

```text
Blueline_One/
├── Blueline_One.ino
├── pin_config.h
├── lv_conf.h
├── LICENSE
├── README.md
├── assets/
│   └── splash.png
├── src/
│   ├── Fonts/
│   │   ├── Xolonium_digits112.c
│   │   ├── Xolonium_digits124.c
│   │   ├── Xolonium_digits134.c
│   │   ├── Xolonium_digits140.c
│   │   ├── Xolonium_pn4D18pt7b.c
│   │   ├── Xolonium_pn4D24pt7b.c
│   │   ├── Xolonium_pn4D32pt7b.c
│   │   ├── Xolonium_pn4D48pt7b.c
│   │   ├── Xolonium_pn4D60pt7b.c
│   │   └── Xolonium_pn4D72pt7b.c
│   └── Images/
│       └── splash_image.c
└── tools/
    ├── img2lvgl.py
    ├── ttf2lvgl.py
    └── Xolonium-Regular.ttf
```

The generated C files in `src/` are required for compilation. The source artwork and font/image conversion tools are for development and are not needed to upload the existing firmware. The source font is subject to its own license; retain applicable license notices when distributing it.

## Installation

1. Download the complete repository as a ZIP or clone it using Git.
2. Extract the project and keep the sketch folder named `Blueline_One`.
3. Open `Blueline_One.ino` in Arduino IDE.
4. Install the ESP32 board package and required libraries.
5. Select the recommended board settings, particularly **Huge APP** and **OPI PSRAM**.
6. Connect the Waveshare board with a data-capable USB-C cable and select its serial port.
7. Verify and upload the sketch.
8. Open Serial Monitor at `115200` if troubleshooting is needed.

## BLE OBD-II Setup

1. Park the vehicle, insert the BLE OBD-II adapter, and turn the ignition on.
2. Power on BlueLine One.
3. Swipe horizontally to **Settings**, then select **BLE**.
4. Select **SCAN**, browse the discovered adapters and select the desired device.
5. Allow BlueLine One to verify and initialize the OBD connection.

A successfully saved adapter can be reconnected through **RECONNECT** and is used for a boot-time reconnect attempt. Use **FORGET** to remove the saved device.

## Controls and Navigation

| Action | Function |
|---|---|
| Swipe left/right | Previous or next gauge / Settings (right-to-left advances) |
| Swipe up/down | No action; prevents accidental changes |
| Double-tap a gauge | Cycle manual display brightness |
| Long-press the MPG value area | Reset saved trip fuel-economy average |
| Hold BOOT and PWR together | Toggle display rotation between 0° and 180° |
| Settings | Access BLE, shift lights, units and other configuration |

Earlier versions used vertical swipes for ring colors and long presses for units, BLE or shift-light settings. These actions have moved into Settings.

### Settings Menu

| Menu | Function |
|---|---|
| BLE | Scan, connect, reconnect or forget an adapter |
| SHIFT | Set the shift RPM and the RPM at which shift lights begin |
| SCREENS | Show/hide individual gauges, enable/disable rings and customize colors |
| BATTERY | Select Lead Acid, AGM or LiFePO4 voltage thresholds |
| ROTATE | Toggle 0°/180° display orientation |
| UNITS | Select display units for each measurement category |
| LATENCY | Toggle average OBD command round-trip latency on gauge screens |
| DEMO | Preview populated gauges without a vehicle connection |

Most configuration is stored using ESP32 Preferences. Demo mode is not saved and is disabled when BLE connects.

### Ring Colors and Gauge Visibility

Go to **Settings → SCREENS**. Swipe horizontally to choose the gauge to configure. Use **SHOW/HIDE** to change visibility, **RING** to toggle its ring, and **COLOR** to open the color editor while the ring is enabled.

Available presets: Cyan, Blue, Red, Yellow, Green, Purple, Magenta and Synthwave. A hue slider provides custom colors. Use **PREV/NEXT** to browse presets, **OK** to save, or **CANCEL** to discard color edits. Turning a ring off preserves its selected color for later use.

### Units

Go to **Settings → UNITS**, swipe sideways to select a category, and tap **CHANGE**.

| Category | Options |
|---|---|
| Speed and estimated range | MPH / km/h; miles / km |
| Temperature | °F / °C (shared by coolant and intake air) |
| Fuel economy | MPG / L/100 km |
| Tire pressure | PSI / kPa / bar |
| Airflow | g/s / L/s |
| Fuel level | US gallons / liters |

### Shift Lights

Go to **Settings → SHIFT**. The default light-start point is 4,500 RPM and the default shift point is 6,500 RPM. Select the field with **NEXT** and adjust it using **LESS/MORE**. Tap to change by 50 RPM or hold to repeat in 250 RPM steps. Select **SAVE** to store changes or **BACK** to discard them.

The shift-light dots spread across the RPM range between the light-start point and shift point. At the selected shift RPM, the RPM and All-In-One screens display a red shift alert. Set thresholds appropriate for your vehicle; BlueLine One is not a substitute for factory engine protection or instrumentation.

### Display Brightness

Double-tap a gauge screen to cycle between the three saved manual brightness modes:

| Mode | Controller brightness value (0–255) |
|---|---:|
| Dim | 60 |
| Medium | 150 |
| Bright | 255 |

**Automatic brightness is not included in v155.** A future experimental version will investigate tail/parking-light (TNS) status as the day/night trigger, avoiding dependence on DRLs or the infotainment display mode.

## OBD-II Data

| Data | Command |
|---|---|
| Adapter voltage | `ATRV` |
| Control-module voltage fallback | `0142` |
| RPM | `010C` |
| Speed | `010D` |
| Coolant temperature | `0105` |
| Throttle position | `0111` |
| Intake air temperature | `010F` |
| MAF airflow | `0110` |
| Standard fuel-level fallback | `012F` |

### Mazda-Specific Data

These manufacturer-specific UDS requests use CAN request header `0x720` (expected response `0x728`). Compatibility beyond the development vehicle is unconfirmed.

| Data | ReadDataByIdentifier command |
|---|---|
| Front-left tire pressure | `222A05` |
| Front-right tire pressure | `222A07` |
| Rear-left tire pressure | `222A06` |
| Rear-right tire pressure | `222A08` |
| Fuel level | `2261B1` |

TPMS values are decoded from Mazda-specific responses. The Fuel screen first attempts the Mazda fuel-level request and falls back to standard fuel-level percentage after repeated failures. The current fuel calculation uses a **45 L** tank capacity configured for the ND MX-5; other vehicles may require different values and calibration.

### Fuel Economy and Driving Range

Instant and average fuel economy are estimated from vehicle speed and MAF data. Estimated range is calculated from remaining fuel and the saved trip-average fuel economy. The average is updated while the MPG or Fuel screen is active. These estimates are not equivalent to factory-calibrated fuel economy or distance-to-empty readings.

## CAN Bus Diagnostics

The built-in Serial Monitor CAN sniffer is intended for development and reverse-engineering vehicle-specific signals not exposed through standard OBD-II PIDs.

With BLE connected and the vehicle safely parked, open Serial Monitor at `115200` baud with **Newline** or **Both NL & CR** selected. Enter:

```text
sniff <seconds> <label> [id=<filter>]
```

Examples:

```text
sniff 10 baseline
sniff 10 tails_off id=09A
sniff 10 tails_on id=09A
sniff 15 lighting id=4XX
```

Capture duration is limited to 1–60 seconds. The optional three-character CAN ID filter supports hexadecimal digits and `X` wildcards. The output summarizes message IDs, frame counts, first/last payload bytes and which bytes changed during the capture.

Normal OBD polling is paused during capture and resumes afterward. Gauge values may temporarily stop updating. BLE adapter bandwidth and CAN filtering support can limit capture completeness; this is not a lossless CAN logger. The lighting examples above are for investigation only and do not imply verified automatic dimming support.

## Known Limitations

- Vehicle-specific TPMS, fuel-level and CAN signal compatibility requires further testing.
- Fuel capacity, fuel economy, volumetric airflow and driving range estimates may be inaccurate for other vehicles or operating conditions.
- Battery bars use voltage thresholds, not a calibrated state-of-charge measurement.
- Live-data refresh speed depends on OBD communication and UI workload; 60 FPS animation is a future goal, not a verified feature.
- AUTO brightness and OTA updates are not implemented in the current baseline.
- The Chronograph is not included in v155.
- BLE adapter compatibility, touch response and power-supply quality can vary.
- This project remains under active development and is not an automotive safety-certified instrument.

## Troubleshooting

### `BLEDevice.h: No such file or directory`

Select **ESP32S3 Dev Module** and verify that the ESP32 board package by Espressif Systems is installed correctly. The BLE headers are provided by that package; avoid installing conflicting legacy BLE libraries.

### Sketch too big / text section exceeds available space

Select **Tools → Partition Scheme → Huge APP (3MB No OTA/1MB SPIFFS)**. Make sure the flash size is set to 16 MB.

### Missing fonts or splash image / linker errors

Upload or download the complete repository, not just the `.ino`. Verify the font `.c` files in `src/Fonts/`, `src/Images/splash_image.c`, and the supplied `lv_conf.h`. Use an LVGL 9-compatible configuration.

### `XPowersLib.h` not found

Install XPowersLib through Arduino Library Manager. The firmware uses it for AXP2101 power-button and rotation-combination handling.

### Duplicate library definitions

Move unused or duplicate libraries completely outside the Arduino `libraries/` directory. Renaming a folder to `_DISABLED` may not prevent Arduino from detecting it. Restart Arduino IDE and rebuild.

### Display blank or OBD values missing

Check the selected board, pin configuration, display-library compatibility, USB power quality and the Serial Monitor output. For OBD issues, check ignition state, BLE connection, adapter compatibility and supported PIDs. Use Settings → DEMO to check the interface without a car connection.

## Roadmap

- Experimental AUTO brightness based on verified tail/parking-light (TNS) CAN status.
- Improved rendering performance and smoother gauge animations toward 60 FPS.
- Further Mazda-specific CAN, TPMS and fuel-level validation.
- Expanded vehicle and BLE adapter compatibility.
- Gear detection, oil temperature and ethanol-content exploration.
- Additional display layouts, fuel-economy refinements and mounting solutions.
- OTA firmware updates, subject to a suitable flash partition layout.

## Contributing

Bug reports, vehicle compatibility feedback, CAN captures and code contributions are welcome. Please include vehicle year/make/model, adapter model, firmware version or commit, Arduino IDE and ESP32 package versions, library versions, and relevant Serial Monitor output or screenshots when reporting an issue.

### Acknowledgments

Thank you to the community contributor who developed and tested the revised dual-core firmware, refreshed gauge interface, settings system and diagnostic tools adopted as the v155 baseline. Community feedback and contributions help shape the future of BlueLine One.

## Disclaimer

BlueLine One is an experimental DIY automotive display. Use it at your own risk. The author is not responsible for vehicle or electrical damage, inaccurate or delayed data, installation problems, driver distraction, traffic violations, personal injury, property damage or misuse of the project.

Do not interact with or configure the display while driving. Mount it securely without obstructing the driver's view or interfering with airbags. Always verify critical vehicle information using factory instrumentation and appropriate diagnostic equipment.

## License

BlueLine One is released under the MIT License. See [LICENSE](LICENSE) for details.

Third-party libraries, fonts, artwork, trademarks and hardware products remain subject to their respective licenses and ownership. Retain required third-party license notices and verify redistribution permissions for contributed assets before publication.
