# Pico MIDI Adapter

RP2350-USB-A prototype for a USB MIDI bridge. The native USB controller
exposes CDC diagnostics and six USB-MIDI Cable ports to the PC. PIO-USB on
GPIO 12/13 enumerates a downstream device. A project-owned TinyUSB Host class
driver parses its MIDI Streaming interface and relays complete four-byte
USB-MIDI event packets in both directions.

The Host class extension uses TinyUSB 0.18.0's application class-driver API
and private `usbh_pvt.h` interface, so it is deliberately pinned to the SDK
TinyUSB version above. It binds one downstream MIDI interface with one Bulk IN
and one Bulk OUT endpoint. Cable counts come from class-specific endpoint
descriptors for standard USB-MIDI interfaces, except for known Roland
fixed-endpoint profiles: SC-8850 (0582:0003, interface 2, six cables) and UM-1
(0582:0009, interface 2, one cable). The SC-8850 reports interface 2 as
vendor-specific (`ff/ff/00` for class/subclass/protocol), so this form is
accepted only for a matching fixed VID/PID/interface profile. The profiles
follow the Linux kernel's `quirks-table.h` entries.
Complete event packets are queued in order; bounded queues stop reading from
the USB endpoint when the opposite side is full.

## Build environment

- Pico SDK: 2.2.0
- TinyUSB: the SDK submodule at 0.18.0
- Pico-PIO-USB: 0.7.2, commit `3c1eec341a5232640e4c00628b889b641af34b28`
- Board target: `waveshare_rp2350_usb_a` (`rp2350-arm-s`), matching the
  RP2350-USB-A schematic linked by Spotpear
- PIO-USB D+: GPIO 12; D- is GPIO 13

## Optional OLED status display

An optional SSD1306-compatible 128×64 I2C OLED is supported at address
`0x3C`, using I2C0 at 100 kHz. Wire module GND to GND, VCC to 3.3 V,
SCL to GP29, and SDA to GP28. The display shows the downstream device and
MIDI-ready state, with six indicators that briefly light when MIDI packets
pass on the corresponding cable in either direction.

The initial screen is transferred one 128-column page per main-loop OLED
step. Runtime changes use 16-column chunks, with one OLED step every 10 ms.
Runtime I2C writes have a 4 ms timeout; startup page writes have a 32 ms
timeout. If the display is absent or fails to respond, the firmware disables
OLED updates and continues USB-MIDI operation. OLED support is enabled by
default and can be excluded at configure time with
`-DPICO_MIDI_ADAPTER_ENABLE_OLED=OFF`.

## Host-side tests

The fixed-device profile lookup, MIDI interface descriptor parser, and shared
packet queue have native C tests that do not require the Pico SDK or hardware.
They cover fixed and descriptor-reported cable counts, stopping at the next
interface, rejecting unsupported endpoint counts and addresses, FIFO ordering,
capacity rejection, ring wraparound, and clearing
queued packets, including completion callbacks from transfers invalidated by
a session reset. Recovery tests cover successful transfers, ordinary failures,
and endpoint STALL handling. Routing tests cover queue backpressure, temporary
downstream unavailability, and unsupported cables. The OLED test checks full
page startup transfers and 16-column incremental updates:

```sh
cmake -S tests -B build-tests
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

Build with:

```sh
cmake -S . -B build-rp2350 \
  -DPICO_SDK_PATH=/path/to/pico-sdk \
  -DPICO_NO_PICOTOOL=1 \
  -DPICO_BOARD=waveshare_rp2350_usb_a
cmake --build build-rp2350 -j
```

`PICO_NO_PICOTOOL=1` skips the SDK's optional picotool download. It produces
ELF and BIN files but no UF2; remove that option when picotool is installed to
generate the UF2 image. With picotool available, an ELF can also be converted
directly:

```sh
picotool uf2 convert build-rp2350/pico_midi_adapter.elf -t elf \
  build-rp2350/pico_midi_adapter.uf2 --family 0xe48bff59
```

## Hardware notes

Spotpear's user guide links the RP2350-USB-A schematic. That schematic shows
the Type-C VBUS and downstream Type-A VBUS on the VSYS supply net; it does not
show a separate VBUS load switch. Verify the actual board revision and measure
the Type-A VBUS/current behavior before connecting a bus-powered device.

### Type-A host hot-plug limitation

The RP2350-USB-A schematic linked from Spotpear's user guide also shows R13
(1.5 kOhm) pulling the USB-A D+ line up to 3.3 V. That is a device-side pull-up.
PIO-USB host detection interprets the resulting full-speed idle line as an
attached device, so the firmware can report one attach at startup even with
nothing plugged in. The permanent pull-up also masks the line transition needed
to report removal. The current firmware observation (`hcd_attach=1`, then no
counter change on repeated plug/unplug; `mount=0`) matches this circuit behavior.

This cannot be corrected reliably in firmware while that pull-up remains
connected: software cannot distinguish the board's own D+ pull-up from a real
device's pull-up. Host hot-plug requires isolating/removing R13 and providing
host-side D+/D- pull-downs, or using a board/host interface designed for host
mode. The current project requirement keeps the board unchanged, so USB-A host
hot-plug remains blocked pending a hardware decision. Confirm the resistor
population on the actual board revision before any rework.

References: [Spotpear RP2350-USB-A user guide](https://spotpear.com/index.php/wiki/Raspberry-Pi-Pico-2-RP2350-USB-A.html),
[linked RP2350-USB-A schematic](https://files.waveshare.com/wiki/RP2350-USB-A/RP2350-USB-A.pdf),
[RP2350-USB-A D+ pull-up investigation](https://qsantos.fr/2025/11/21/fixing-the-rp2350-usb-a-not-working-as-usb-host/).

The PC-side VID/PID (`CAFE:4067`) is for this prototype only. The CDC
interface is diagnostic. The MIDI interface always exposes six cables with
Jack strings for SC-8850 PART A-D and MIDI OUT 1-2. This fixed maximum keeps
the PC-side descriptor stable across downstream device changes. With a
one-cable UM-1, only cable 0 is forwarded and the other five cables are
ignored. Windows port names and the SC-8850 cable-to-port mapping still need
confirmation on Windows 11 and hardware.

## Hardware verification sequence

1. Check the Type-A VBUS wiring and actual current on this board revision.
2. Connect Type-C to the PC and confirm one USB device with CDC and six MIDI
   cables appears. Record the exact Windows MIDI IN/OUT labels.
3. Open the CDC diagnostic port, then connect SC-8850 to Type-A. Confirm the
   printed VID/PID, MIDI interface number 2, six input/output cables, and
   endpoint values.
4. Test each SC-8850 port in both directions, preserving ordering and long
   SysEx data. Verify each Jack label against the physical port mapping.
5. Repeat with UM-1, then unplug/reconnect both devices and check recovery.

For a STALL, the Host driver sends the standard `CLEAR_FEATURE(ENDPOINT_HALT)`
request. After it succeeds, the PIO-USB endpoint is closed and reopened to
reset its data toggle before transfers resume. The clear request is retried up
to three times; an endpoint remains blocked if recovery fails and needs a
device reconnect. Other transfer failures are retried while retaining queued
MIDI packets.

## Hardware verification status (2026-12-31)

Confirmed on the Spotpear RP2350-USB-A with SC-8850 connected at adapter
startup:

- Windows enumerates the adapter as a USB-MIDI device with six ports and a CDC
  diagnostic port.
- PIO-USB enumerates SC-8850 (`0582:0003`). The Host driver opens interface 2
  with six input and six output cables (`IN=81`, `OUT=01`).
- MIDI data transfer and sound output were confirmed by the user.

Still unverified: every individual cable in both directions, long SysEx,
UM-1, Windows port naming, Type-A VBUS/current, and STALL recovery. Hot-plug
remains limited by the board's D+ pull-up described above; the confirmed
working setup connected SC-8850 before powering/reconnecting the adapter.
PC-originated packets are held until the downstream queue accepts them; cables
not supported by the connected device are deliberately discarded.
