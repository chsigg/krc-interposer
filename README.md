# KRC Interposer

![KRC Interposer](images/interposer.png)

The KRC Interposer upgrades a standard Miele induction stove dial into a closed-loop temperature controller for Kuhn Rikon Comfort (KRC) Bluetooth cookware, including the Duromatic pressure cooker and Hotpan.

During everyday cooking it stays completely transparent — the stove obeys the physical knob as normal, and the Bluetooth controller remains in deep sleep until smart temperature control is initiated. An optional [companion app](https://github.com/chsigg/krc-app) displays live temperature plots, target temperature, and diagnostic logs over Bluetooth.

[![KRC Interposer in action](https://img.youtube.com/vi/Ic5JpSSapok/maxresdefault.jpg)](https://www.youtube.com/watch?v=Ic5JpSSapok)

## How It Works

* **Normal Cooking (Passthrough):** While idle, a tiny companion microcontroller on the stove side mirrors the physical knob voltage directly to the stove while the Bluetooth board sleeps.
* **Waking Up:** Turning the knob past `0` into the stove's **Boil** position wakes the Bluetooth controller, which begins scanning for a KRC lid while leaving the stove under normal manual control until a lid connects.
* **Temperature Control:** Once a lid connects, a short chime confirms control and dial marks **1 to 9** become a **30 °C – 120 °C** temperature scale. When the pot is 20 °C or more below target, the interposer engages the stove's native boost levels for rapid heating, then hands off to predictive proportional control as the pan nears setpoint.
* **Shutting Down & Fail-Safes:** Turning the knob to **Off** immediately cuts stove output. A quick pass through **Off** (under 5 seconds) keeps the Bluetooth connection and target temperature intact; holding **Off** for 5 seconds chimes and returns to deep sleep. If the lid signal drops, an alert chime plays and power falls to a safe minimum; if the Bluetooth board loses USB power or stops responding mid-cook, the stove-side chip independently cuts output until the knob is turned back to **Off**.

## Hardware Design

The stove's `5 V` dial line is a current-limited sensor reference (`500 µA` through the stock `10 kΩ` knob) referenced to the stove's internal ground, so it cannot power a Bluetooth radio directly. To solve this safely, the hardware splits into two small breakaway boards joined by a USB-C cable:

* **Stove Board (`PIC16F17114` + `ISO7021DR`):** Powered from the stove's `5 V` dial rail. Rather than energizing the `10 kΩ` knob continuously, the PIC pulses the potentiometer for ~1 ms per sample and drives the stove from a buffered analog output (DAC). Combined stove-side current stays around `100–325 µA` — less than the passive knob it replaces — while a capacitive digital isolator separates stove electronics from the USB side.
* **XIAO Board (`Seeed Studio XIAO nRF52840` + Piezo Buzzer):** Powered from a `5 V` USB supply; handles BLE connections, closed-loop temperature control, and audible chimes.

![Schematic](images/schematic.png)

For the Front/Back 3D assembly diagram, bill of materials, connector pinouts, and PIC/XIAO flashing steps, see the **[Assembly & Flashing Guide](ASSEMBLY.md)**.

## Development

Built with PlatformIO (Arduino framework for the XIAO nRF52840) and Microchip XC8 (`PIC16F17114`):

```bash
pio run -e xiaonrf52840   # Build XIAO application firmware
pio test -e native        # Run host unit tests (doctest + ArduinoFake)
```

* [`kicad/`](kicad/) — KiCad 10 schematic, two-board breakaway PCB layout, and 3D models.
* [`pic/`](pic/) — Companion `PIC16F17114` C firmware and XIAO-based Low-Voltage Programmer (`env:pic`).
* [`lib/`](lib/) & [`test/`](test/) — Hardware-independent C++17 control logic and `doctest` unit tests.
* [`src/`](src/) — XIAO nRF52840 firmware entry point, BLE Central/Peripheral services, UART link, and piezo driver.
