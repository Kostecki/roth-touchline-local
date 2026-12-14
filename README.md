# Roth Touchline SL — local control

Gives the Roth Touchline SL underfloor heating a local readout and control path in Home Assistant, independent of Roth's cloud. The stock `touchline_sl` integration is cloud-only: when Roth's portal is down, every `climate.*` zone goes `unavailable` and room temperatures are visible only on the physical thermostats.

The plan is an ESP32 running ESPHome that taps the **RS (RJ12) bus** between the controller and its WiFi internet module, decodes the frames (room temps, setpoints) and exposes a climate entity per zone over Thread — the same stack as [hood-automation](https://github.com/Kostecki/hood-automation) and [smart-usb-relay](https://github.com/Kostecki/smart-usb-relay).

The tap is **passive first**: listen-only alongside the stock WiFi module, with nothing cut and nothing driving the bus. The end goal is to **replace** the Roth WiFi module with the ESP, which then answers the controller itself and can also write setpoints. The Roth cloud and app go away at that point.

## Status

- **Tap point confirmed.** The controller's two RS sockets are the same bus: the WiFi module works from either one. The spare socket can be tapped with a plain RJ12 6P6C cable, with nothing cut.
- **Module web page: dead end.** It's cloud-only by design, with no local login or API.
- **Next:** measure the socket's pins with a multimeter, then make a logic-analyser capture while changing a setpoint.

See `planning/roth-project-notes.md` (private) for the full findings, shopping list and bring-up plan.

### Protocol: what is confirmed and what is assumed

These are best guesses taken from [agirilovich/Tech_RS-mqtt-gateway](https://github.com/agirilovich/Tech_RS-mqtt-gateway). That project reads a **different but related** TECH controller (a boiler controller with a GSM module, not the L-series). TECH protocols vary by model, so each point is a guess until it is marked as confirmed on this controller.

- **RJ12 pinout:** 1 = data module→controller, 2 + 4 = GND, 3 = data controller→module, 5 + 6 = supply (~15 V there; may be absent here because the module is USB-powered). The pin numbering's orientation isn't stated, so confirm it with the meter.
- **Electrical (confirmed by capture 2026-12-14):** single-ended serial, not RS485, all lines under 2 V. GND is pin 2. One direction on pin 1, the other on pin 3 (pin 5 carries a copy of pin 3). 9600 baud, decodes with inverted polarity.
- **Framing (confirmed by capture 2026-12-14):** same family as the reference project. Frames start with `02 26`, then the address `FF F4` (internet module), then data blocks, and end with `02 18` + CRC-16 (init `0xFFFF`, reflected poly `0x8408`, over the bytes before `02 18`). Where the L-11 keeps zone temperatures and setpoints is still unknown, and will be found by capture.
- **Listen only.** That gateway acts as a bus device and ACKs every frame. This one must not, because the stock WiFi module is already on the bus.

## Layout

| Path | What |
|---|---|
| `planning/` | Private: findings, shopping list, bring-up plan, photos, manual (gitignored) |
| `captures/` | Logic-analyser captures of the RS bus (gitignored) |
| `tools/` | `rs_decode.py`: decode a sigrok capture into frames and the controller's ASCII messages |
| `firmware/` | ESPHome package (added once the electrical interface is measured) |
| `homeassistant/` | Any helper automations/templates on top of the climate entities |

## How it will connect

```
room thermostats ──868 MHz──> Softline 8ch controller (L-11) ──RJ12 "RS"──> Roth WiFi module ──WiFi──> Roth cloud
                                        │  (two RS ports; one spare)
                                        └──RJ12 "RS" tap──> [ESP32 / ESPHome] ──Thread──> Home Assistant
```

The tap goes in the **spare RS socket**. The socket-swap test confirmed both sockets are the same bus. An inline Y-tap on the module's cable remains the fallback if the spare socket ever turns out to behave differently.
