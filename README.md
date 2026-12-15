# Roth Touchline SL — local control

Gives the Roth Touchline SL underfloor heating local readout and control in Home Assistant, independent of Roth's cloud. The stock `touchline_sl` integration is cloud-only: when Roth's portal is down, every `climate.*` zone goes `unavailable` and room temperatures are visible only on the physical thermostats.

An ESP32 running ESPHome **replaces the Roth WiFi internet module**. It plugs into the controller's RS (RJ12) socket, answers the controller as its internet module, and exposes a climate entity per zone over Thread — the same stack as [hood-automation](https://github.com/Kostecki/hood-automation) and [smart-usb-relay](https://github.com/Kostecki/smart-usb-relay). The Roth cloud and app go away with the module.

## Status

- **Working on the bench** (ESP32-C6 DevKit on a breadboard): the controller accepts the ESP as its internet module, dumps every zone to it after each connect, and takes setpoint writes. An overnight run answered ~615,000 frames without a miss, a reconnect or a CRC error.
- **Firmware** (`firmware/`): one climate entity per zone (temperature, setpoint, heating/idle, humidity), plus temperature, setpoint, humidity, battery and heating entities.
- **PCB:** designed (`hardware/`, `SPEC.md`), not yet ordered. **Next:** order and solder it, then a printed case.

## How it works

Everything below is confirmed by logic-analyser captures on this controller (Softline Controller 8 ch master, L-11, firmware 1.0.4) and by the ESP taking the module's place.

- **Electrical:** single-ended serial, not RS485, 9600 8N1, inverted. RJ12 pin 2 is GND. Pin 3 carries controller → module (pin 5 is a copy). Pin 1 carries module → controller: a ~5 kΩ pull-up to ~2.8 V inside the controller, pulled low to send, so the ESP drives it through an open-collector transistor. The port supplies no power.
- **Framing:** `02 26`, the address `FF F4` (internet module), data blocks, `02 18`, CRC-16/MCRF4XX over the bytes before `02 18`. The framing family matches [agirilovich/Tech_RS-mqtt-gateway](https://github.com/agirilovich/Tech_RS-mqtt-gateway), which reads a different TECH controller.
- **Link:** the controller is the master. It sends a frame every ~30 ms and the module answers each one. Every frame carries the sender's data and an acknowledgement of the other side's last message, with running byte counts. Messages are a header (class and length) followed by fragments.
- **Start-up:** with no module answering, the controller probes every 3 s. The module answers with a hello and a status message. The controller then sends `<INIT|6|1|ROTH>` and dumps its state as text messages: `<SU|…>` (system), `<MI|…>` (menus) and `<LISTWY|…>` (zones).
- **Zones:** objects `id,parent,type,fields`. Type 101 is a zone's state (temperature, setpoint, heating, signal, battery, humidity), type 102 its writeable setpoint object, type 200 its name. After the dump, the controller sends a zone's type-101 object whenever it changes.
- **Setpoint write:** the module sends `<X|1.2.13|<102 id>,<mode>,0,<setpoint×10>,0>`. The wireless thermostats pick up the new setpoint a few minutes later.

## Open questions

- **Would this work on a controller that has never had a WiFi module?** The ESP replays the existing module's hello and status bytes, including its MAC address and a `4148` value, and this controller accepted them without a registration. A new controller might need its Internet module setting switched on, might ignore an unregistered module, or might not accept another module's identity. The manual's registration step (controller: Fitters menu → Internet module → Registration, and confirm on the module) has never been captured on the bus. To find out: capture a registration with the real module while the ESP only listens, then have the ESP do it.
- Several fields are not understood: the status records the module sends, the `6100` in setpoint objects, and the 102 object's mode values other than 3.

## Layout

| Path | What |
|---|---|
| `SPEC.md` | PCB design: RJ12 jack, C6 DevKit, receive resistor, 2N3904 transmit stage, CONTROL/LISTEN jumper |
| `firmware/` | ESPHome package `roth-touchline.yaml` and the `roth_rs` external component; `local.yaml` builds the device from the working copy |
| `hardware/` | KiCad 10 project, with the `Roth_RS` library (DevKit symbol and socket footprint, the RJ12 jack on hand) |
| `hardware/rj12-fit-test/` | 3D-printable plate (and its generator) for checking the RJ12 footprint against the real jack |
| `hardware/case/` | Wall-mounted case with a snap-on lid: `build_case.py` builds it in Fusion; STLs for printing (M3 short heat-set inserts, 2 × M3×5) |
| `scripts/fab.sh` | ERC + DRC (with schematic parity), then gerbers, drill files and a parts list into `fab/` |
| `fab/` | Order files: `roth-rs-interface-gerbers.zip` for a bare 2-layer PCB, `roth-rs-interface-parts.csv` |
| `tools/` | `rs_decode.py`: decode a sigrok capture into frames and the controller's ASCII messages |
| `planning/` | Private: findings, measurements, photos, manual (gitignored) |
| `captures/` | Logic-analyser captures of the RS bus (gitignored) |

## Firmware

`firmware/roth-touchline.yaml` is an ESPHome package (ESPHome 2026.10.0 or newer) for an ESP32-C6-DevKitC-1 with RX on GPIO23 and TX on GPIO22. The ESPHome dashboard pulls it, and the `roth_rs` component, from GitHub, so changes pushed to `main` reach the device the next time you press **Install** there.

1. In the dashboard's **Secrets**, add `thread_tlv` and an API key, `underfloor_heating__api_encryption_key` (`openssl rand -base64 32`; it also encrypts OTA). For a device that's already in Home Assistant, reuse its current key, or Home Assistant loses the connection until you enter the new one. `firmware/secrets.example.yaml` explains how to get the Thread TLV.
2. Create a new device, skip the Wi-Fi questions, and replace its YAML with:

   ```yaml
   substitutions:
     name: underfloor-heating
     friendly_name: Gulvvarme
     api_key: !secret underfloor_heating__api_encryption_key
     thread_tlv: !secret thread_tlv

   packages:
     roth_touchline:
       url: https://github.com/Kostecki/roth-touchline-local
       files: [firmware/roth-touchline.yaml]
       ref: main
       refresh: 0s # fetch the latest main on every build
   ```

   Other wiring: override `rx_pin`, `tx_pin`, `variant` and `flash_size` in `substitutions`.
3. Flash the DevKit over its **USB** port (not UART): **Install → Plug into this computer** (Chrome or Edge). It joins your Thread network as a router and Home Assistant discovers it. Later updates: **Install → Wirelessly**.

To build from a local checkout instead, including uncommitted changes: copy `firmware/secrets.example.yaml` to `firmware/secrets.yaml`, fill it in, then `uvx esphome run firmware/local.yaml`.

Entities: a device per room (Soveværelse, Kontor, Entre, Badeværelse, Stue), each in its area, with a thermostat and Temperature, Setpoint, Humidity, Battery and Heating; on the main device, Uptime, Bus frames, Bus CRC errors and Restart. The rooms and their zone ids are in `roth-touchline.yaml`.

## PCB

50 × 52 mm, 2 layers, every part through-hole and hand-soldered (`SPEC.md`). Build the order files with:

```sh
KICAD_CLI=/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli scripts/fab.sh
```

Before ordering, print `fab/roth-rs-interface-1to1.pdf` at 100 % and lay the DevKit and the RJ12 jack on it. Upload `fab/roth-rs-interface-gerbers.zip` to JLCPCB as a bare board (no assembly). Parts: `fab/roth-rs-interface-parts.csv`, plus two 1×16 2.54 mm female headers for the DevKit and a jumper cap for JP1. R5 is optional (DNP).

## How it connects

```
room thermostats ──868 MHz──> Softline 8ch controller (L-11) ──RJ12 "RS"──> [ESP32 / ESPHome] ──Thread──> Home Assistant
```

The controller has two RS sockets on the same bus; the ESP takes the Roth WiFi module's place in either one. Only one module may answer the controller: with the Roth module plugged in as well, set the ESP to listen-only (the PCB's JP1 jumper in LISTEN).
