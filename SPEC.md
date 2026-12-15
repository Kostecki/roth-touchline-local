# Roth RS bus interface v1.0 — design

A small, fully hand-soldered board (bare PCB from JLC, no assembly) that plugs into the Roth Touchline SL controller's RS (RJ12) socket and connects it to an ESP32-C6-DevKitC-1 running ESPHome over Thread (Thread only: the firmware has no `wifi:` block, so the C6's WiFi stays off). The ESP replaces the Roth WiFi module: it answers the controller as its internet module, reads every zone and writes setpoints (bench-proven on an ESP32-C6, including an overnight run). A jumper (JP1) disconnects the transmit path for listen-only use.

Bus facts this design rests on (measured, see the README and the private notes):

| RJ12 pin | Signal | Measured |
|---|---|---|
| 1 | Module → controller data (controller RX) | ~5 kΩ pull-up to ~2.8 V in the controller. The module pulls it low to send. Inverted UART, 9600 8N1 |
| 2 | GND | Verified against the controller's sensor GND and +5V terminals |
| 3 | Controller → module data (controller TX) | Inverted UART, 9600 8N1, idles low, highs ~2.8 V. Read directly by an ESP32-C6 through 1 kΩ with 0 CRC errors; an unpowered ESP doesn't load it |
| 4 | Ground-side, ~38 Ω to pin 2 | Also tied to GND: the Roth module's 4-wire cable has no pin 2 |
| 5 | Copy of pin 3 | Not used |
| 6 | Driven by the module (~1.4 V static), 0 V without it | Purpose unknown; DNP option to drive it |

No supply comes from the RJ12, so the board is powered through the DevKit's own USB-C.

## Electrical

- **J1**: RJ12 6P6C side-entry PCB jack, tab down, through-hole (the one on hand; it does not match `planning/rj12-drawing.jpg`: body 12.2 × 15 × 14.6 mm, 2.28 mm split pegs 11.72 mm apart, pins 2.04 mm apart in a row, rows 2.5 mm apart, measured and checked with the printed plate in `hardware/rj12-fit-test/`), plugged into the controller with the same cable as the breakout. Footprint `hardware/Roth_RS.pretty/RJ12_6P6C_SideEntry_OnHand`, drawn from those measurements: the near pin row 8.25 mm and the pegs 5.96 mm behind the front face, pin holes 1.0 mm, peg holes 2.2 mm so the split pegs latch. Pad numbers follow the breakout wiring: pad 1 = Yellow, in the far row at the outer end, opposite Orange (pad 6) at the other end of the near row. Checked against the breakout jack: seen from below with the opening at the top, Yellow is bottom right and Orange top left.
- **Ground (pins 2 and 4)**: both tied to GND, so two cables work. The WiFi module's own cable only has pins 1, 3, 4 and 6 and grounds through pin 4; the 6-wire bench cable has both. At ~0.55 mA, pin 4's ~38 Ω shifts the level by about 0.02 V. Both cables are straight (pin 1 to pin 1); a reversed cable would put GND on the controller's data output.
- **Receive (pin 3)**: J1.3 → R1 (1 kΩ) → GPIO.
  - 1 kΩ is what the bench C6 runs on (0 CRC errors). Checked that an unpowered ESP doesn't load the line: with the WiFi module running, pin 3 read 0.80–0.85 V both with the unpowered C6 connected through 1 kΩ and with it disconnected.
- **Transmit (pin 1)**: open-collector. Q1 **2N3904** (TO-92, on hand), emitter to GND, collector → R2 (100 Ω) → JP1 → J1.1.
  - Base from a GPIO through R3 (10 kΩ; 7.5 kΩ also fine): ~0.26 mA base current against a ~0.55 mA load, so Q1 saturates (V_CE ≈ 0.1 V).
  - R4 (100 kΩ) base to emitter: off while the ESP boots or is unpowered, so the line is released.
  - GPIO high → Q1 on → line low, so a normal (non-inverted) UART TX on the base produces the inverted wire signal.
  - The ESP never drives pin 1 high: a push-pull 3.3 V output would back-feed the controller's 2.8 V rail.
  - **JP1**: 1×3 2.54 mm header with a jumper cap (on hand). Pin 1 = J1.1 (bus), pin 2 (middle) = R2 (transmit stage), pin 3 = not connected.
    - **Cap on 1–2 (CONTROL)**: the ESP is the controller's internet module: it reads every zone and writes setpoints (normal use).
    - **Cap on 2–3 (LISTEN)**: cap parked, transmit disconnected: hardware listen-only, e.g. next to a Roth WiFi module or to rule the ESP out when debugging the bus. Parked on the transistor side, so nothing extra hangs on the bus line.
- **Pin 6 (DNP)**: GPIO → R5 → J1.6, unpopulated, in case the controller needs the module's pin-6 level. Value chosen if it's ever needed.
- **No ESD diodes**: low-leakage ESD diodes are SMD-only, and surge TVS diodes (SMF5.0CA, SA5.0CA, P6KE6.8CA) leak up to hundreds of µA at 5 V, too much against pin 1's ~5 kΩ pull-up. R1 limits the current into the ESP's own pin protection; pin 1 only reaches Q1's collector (40 V) through R2. The bench C6 ran without any.
- **U1**: ESP32-C6-DevKitC-1 v1.2 (ESP32-C6-WROOM-1-N8, PCB antenna) on two 1×16 2.54 mm female headers, powered by its own USB-C (either port). The same board that ran as the module on the bench, including an overnight run. Chosen over the H2 SuperMini: proven on this bus, better antenna; size doesn't matter next to the Roth module it replaces (a thermostat-sized wall box).
- **Debug**: J2, a 1×3 2.54 mm pin header for logic-analyser leads: `GND`, `RX` (J1.3, controller → ESP), `TX` (J1.1, ESP → controller).

### U1 pin map

| GPIO | Signal | Notes |
|---|---|---|
| 23 | RS_RX (from J1.3 via R1) | UART RX, inverted in firmware. As on the bench |
| 22 | RS_TX_BASE (Q1 base via R3) | UART TX, not inverted (Q1 inverts); R4 pull-down. As on the bench |
| 21 | PIN6_DRIVE (DNP R5) | |
| 16, 17 | not used | wired to the DevKit's USB-UART bridge, which drives GPIO17 |
| 4, 5, 8, 9, 15 | not used | strapping pins (8 = onboard RGB LED, 9 = BOOT) |
| 12, 13 | not used | native USB |

## PCB

KiCad 10 project in `hardware/` (`Roth RS Interface.kicad_pro`); `scripts/fab.sh` runs ERC and DRC (with schematic parity) and writes the gerbers, drill files and a parts list to `fab/`.

- 2 layers, 50 × 52 mm, 1.6 mm. Signals on 0.3 mm traces, no vias; GND is a pour on both layers.
- **U1** on the left, its top edge flush with the board's top edge: the antenna overhangs the board, so there's no copper under it. Both USB-C ports at the bottom edge.
- **J1** bottom right, overhanging the bottom edge by 2.2 mm so its opening is flush with the outside of the case: the USB and RJ12 cables leave the same side.
- Between them, top to bottom: R1, R3, R5 (DNP), Q1 and R4; R2 upright on the right; JP1 horizontal above J1, labelled `LISTEN` over pins 2–3 and `CONTROL` under pins 1–2; J2 (`GND` `RX` `TX`) in line with it; the two headers sit halfway between R4 and J1, centred on J1 like the jack itself between the DevKit and the edge.
- 2 × M3 holes (3.2 mm, no copper): top right, and under the DevKit's USB end (screw the board down before plugging the DevKit in). They screw into M3 heat-set inserts in the case (`hardware/case/`).
- Silkscreen: each resistor's reference and value where its body goes (`R1 1k`), `Roth Touchline SL` / `Local Control` / `v1.0` under the DevKit, the DevKit outline with `UART`/`USB` at its port end.
- Hand-soldered from parts on hand: the resistors, Q1, J1, JP1 (1×3 header + jumper cap), J2 (1×3 header) and two 1×16 female headers for the DevKit. Bare PCB order only, no PCBA.

## Firmware

`firmware/roth-touchline.yaml` as it is: its defaults are this board (`variant: esp32c6`, `rx_pin: GPIO23`, `tx_pin: GPIO22`, not inverted). The ESP answers the controller from boot.

## Case

Later: Fusion-scripted, like smart-usb-relay, once the board outline is fixed.

## Bench tests

Done on this DevKit before the layout: TX stage, module emulation with setpoint writes, overnight run (2026-12-14/15).
