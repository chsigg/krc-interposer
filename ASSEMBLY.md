# Assembly & Flashing Guide

[interposer.kicad_pcb](kicad/interposer.kicad_pcb) is a two-board breakaway panel joined along a central mousebite bridge: the **Stove Board** interfaces with the induction hob and physical dial, while the **XIAO Board** holds the BLE controller and piezo buzzer. Both halves can be populated before or after snapping them apart along the perforated line.

![PCB Assembly](images/assembly.png)

## Bill of Materials & Placement

**Stove Board**

| Designator | Side | Part / Value | Package | Role & Orientation |
| :--- | :--- | :--- | :--- | :--- |
| `IC2` | Front | `ISO7021DR` | SOIC-8 | Digital isolator; Pin 1 dot faces **top-right** (`◀` marker) |
| `R2` | Front | `10 kΩ` | 0805 | `MCLR` pull-up to `+5V` |
| `C1` | Front | `10 µF` | 0805 | Stove-side `+5V` bulk/bypass capacitor (`≥ 10 V` ceramic) |
| `C4` | Front | `100 nF` | 0805 | Isolator XIAO-side (`VBUS_ISO`) bypass capacitor |
| `J3` | Front | `Same Sky UJ20-C-H-G-SMT-P16-TR` | USB-C SMD | Isolated inter-board link receptacle |
| `J1` | Front | PCB edge fingers | RAST 2.5 (3-pin) | Integral card-edge fingers for the stove harness |
| `IC1` | Back | `PIC16F17114-I/SN` | SOIC-8 | Companion MCU; Pin 1 dot faces **bottom-left** (`▶` marker) |
| `R3` | Back | `220 Ω` | 0805 | Dial excitation series resistor |
| `R4` | Back | `270 kΩ` | 0805 | Dial wiper pull-down resistor |
| `C3` | Back | `10 nF` | 0805 | Dial reference (`DIAL_REF`) filter capacitor |
| `J2` | Back | `JST S3B-XH-A` | 1×03 THT (`2.50 mm`) | Right-angle dial header; body sits on **Back**, pins solder on **Front** |

**XIAO Board**

| Designator | Side | Part / Value | Package | Role & Orientation |
| :--- | :--- | :--- | :--- | :--- |
| `J4` | Front | `Same Sky UJ20-C-H-G-SMT-P16-TR` | USB-C SMD | Inter-board link receptacle |
| `B1` | Front | `Murata PKLCS1212E4001-R1` | `12 × 12 mm` SMD | External-drive passive piezo buzzer (non-polarized) |
| `R1` | Front | `220 Ω` | 0805 | Buzzer series resistor |
| `U1` | Back | `Seeed Studio XIAO nRF52840` | Castellated SMD | Mount flat onto **Back**; USB-C port faces **`J4` edge**, Pin 1 (`D0`) aligns with double-dot marker |

**Assembly Order**
1. Populate **Front** SMD parts first (`J3`, `J4`, `IC2`, `B1`, and `0805` passives `R1`, `R2`, `C1`, `C4`) while the back face is flat.
2. Populate **Back** SMD parts (`IC1`, `U1` castellated pads leaving the underside battery pads unconnected, and `0805` passives `R3`, `R4`, `C3`).
3. Insert through-hole `J2` on the **Back** of the Stove Board last and solder its three pins on the **Front** between `IC2` and `J3`.

## Connector Pinouts & Cabling

* **`J1` — Stove Harness** *(Front card-edge fingers, left-to-right in Front view)*:
  * **Pad 1 (Left):** `+5V` — stove `5 V` dial reference rail.
  * **Pad 2 (Middle):** `STOVE_SIG` — analog voltage output (`PIC RA0 / DAC1OUT1`) to the stove; also serves as `ICSPDAT` during PIC programming.
  * **Pad 3 (Right, separated by polarization slot):** `GND_PIC` — stove-side ground.
* **`J2` — Physical Dial** *(Back 3-pin JST-XH header for a `10 kΩ` potentiometer, left-to-right in Back view)*:
  * **Pad 1 (Left, `▽` marker / square pad):** `GND_PIC` — `0 V` end of the dial.
  * **Pad 2 (Middle):** `DIAL_SIG` — dial wiper (`PIC RA4`).
  * **Pad 3 (Right):** `DIAL_REF` — pulsed `+5 V` dial excitation (`PIC RA5` through `R3`).
* **`J3 ↔ J4` — Inter-Board Link & XIAO Power:**
  * `J3` and `J4` repurpose USB-C connectors for a custom `3.3 V` UART link (`VBUS` = `+3V3` from XIAO to isolator Side 2, `GND` = `GND_XIAO` / `GND_ISO`, `D+` = `7750`-baud UART PIC → XIAO, `D-` = `7750`-baud UART XIAO → PIC). **Never plug `J3` or `J4` into a computer or USB charger.**
  * For normal stove operation, use a **standard 4-wire USB 2.0 USB-C to USB-C cable** (without `SBU` wires) so `SBU1/SBU2` (`MCLR`) stays disconnected and full galvanic isolation across `ISO7021DR` is preserved.
  * Plug `5 V` USB power into the **Seeed Studio XIAO nRF52840's own onboard USB-C port**.

## Firmware Flashing

* **XIAO nRF52840 (`U1`):** Flash over the XIAO's onboard USB-C port:
  ```bash
  pio run -e xiaonrf52840 -t upload
  ```
* **PIC16F17114 (`IC1`):** Pre-built binaries are checked in at [pic/firmware.hex](pic/firmware.hex) and [pic/firmware_data.h](pic/firmware_data.h). Because `ISO7021DR` isolates power and uses unidirectional channels, Low-Voltage Programming (LVP) requires powering **both** sides of `IC2`, routing `MCLR` (`SBU`) and `ICSPCLK` (`D-` → `IC2` → `RA1`) over a **full-featured (24-pin) USB-C cable** into `J3`, and connecting `ICSPDAT` (`RA0`) via `J1` Pad 2:
  * **Using the XIAO Board as Programmer (`env:pic`):**
    1. Connect `J4 ↔ J3` with a **full-featured USB-C cable** (wires `SBU` for `D10` → `MCLR` and `D-` for `D1` → `ICSPCLK`).
    2. Attach three temporary clip leads from the XIAO to `J1` (see [pic/programmer.cpp](pic/programmer.cpp)):
       * `J1` Pad 1 (`+5V`, Left) ↔ XIAO `3V3`
       * `J1` Pad 2 (`STOVE_SIG`, Middle) ↔ XIAO `D9` (`ICSPDAT`)
       * `J1` Pad 3 (`GND_PIC`, Right) ↔ XIAO `GND`
    3. Connect the XIAO's onboard USB-C port to a computer and run `pio run -e pic -t upload -t monitor` (`programmer.cpp` waits for the `115200`-baud USB serial connection before starting LVP and printing `Verification Successful!` and `Done.`).
    4. Remove the three `J1` clip leads, upload the main XIAO firmware (`pio run -e xiaonrf52840 -t upload`), and replace the inter-board link with a standard USB 2.0 USB-C cable.
  * **Using a Microchip MPLAB Snap / PICkit (LVP):** Power both `J3` (`VBUS_ISO`, `GND_ISO`) and `J1` (`Pad 1`, `Pad 3`) from a shared `3.3–5.0 V` bench supply, connect `MCLR` to `J3` `SBU1/SBU2`, `PGC / ICSPCLK` to `J3` `D-`, and `PGD / ICSPDAT` to `J1` `Pad 2`, and flash [pic/firmware.hex](pic/firmware.hex) (for example, `ipecmd -P16F17114 -TPSNAP -Fpic/firmware.hex -M -OL`).
  * To rebuild [pic/firmware.hex](pic/firmware.hex) and [pic/firmware_data.h](pic/firmware_data.h) after editing [pic/firmware.c](pic/firmware.c), compile with Microchip XC8 for `PIC16F17114` and run `python pic/hex_to_header.py`.

## Bench Verification

* **Power-On Hold & Passthrough:** Apply `5.0 V` across `J1` Pad 1 and Pad 3 with the `10 kΩ` dial connected to `J2`. `J1` Pad 2 should hold `0.00 V` after power-up until the dial is turned to **Off** once, then sweep smoothly from `0 V` up to `~5 V` (Boil).
* **Stove-Side Current:** At `5.0 V` on `J1` Pad 1, expected Stove Board draw is roughly `~100 µA` at **Off**, `~325 µA` peak at mid-scale, and `~260 µA` at **Boil** (below the `500 µA` passive load of the stock `10 kΩ` dial).
* **Isolated Wake & Shutdown:** With `J1` powered separately from the XIAO's USB supply and linked via `J3 ↔ J4`, turning the dial to **Boil** should wake the XIAO (power-on beep), and holding **Off** for `5 s` should sound the shutdown beep and return the XIAO to deep sleep.
