# Pico MIDI Adapter

RP2350-USB-A prototype for a USB MIDI bridge. The native USB controller
exposes CDC diagnostics and six USB-MIDI Cable ports to the PC. PIO-USB on
GPIO 12/13 enumerates a downstream device. A project-owned TinyUSB Host class
driver parses its MIDI Streaming interface and relays complete four-byte
USB-MIDI event packets in both directions.

The Host class extension uses TinyUSB 0.18.0's application class-driver API
and private `usbh_pvt.h` interface, so it is deliberately pinned to the SDK
TinyUSB version above. It binds one downstream MIDI Streaming interface with
one Bulk IN and one Bulk OUT endpoint. Cable counts come from class-specific
endpoint descriptors, except for known Roland fixed-endpoint profiles: SC-8850
(0582:0003, interface 2, six cables) and UM-1 (0582:0009, interface 2, one
cable). These profiles follow the Linux kernel's `quirks-table.h` entries.
Complete event packets are queued in order; bounded queues stop reading from
the USB endpoint when the opposite side is full.

## Build environment

- Pico SDK: 2.2.0
- TinyUSB: the SDK submodule at 0.18.0
- Pico-PIO-USB: 0.7.2, commit `3c1eec341a5232640e4c00628b889b641af34b28`
- Board target: `waveshare_rp2350_usb_a` (`rp2350-arm-s`), matching the
  RP2350-USB-A schematic linked by Spotpear
- PIO-USB D+: GPIO 12; D- is GPIO 13

## Host-side tests

The fixed-device profile lookup, MIDI interface descriptor parser, and shared
packet queue have native C tests that do not require the Pico SDK or hardware.
They cover fixed and descriptor-reported cable counts, stopping at the next
interface, rejecting unsupported endpoint counts and addresses, FIFO ordering,
capacity rejection, ring wraparound, and clearing
queued packets, including completion callbacks from transfers invalidated by
a session reset. Recovery tests cover successful transfers, ordinary failures,
and endpoint STALL handling. Routing tests cover queue backpressure, temporary
downstream unavailability, and unsupported cables:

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

The firmware build has been checked. Hardware enumeration, Windows port
names, MIDI transfer, VBUS current, and repeated hot-plug behavior still
require physical-device verification. STALL recovery and the three-attempt
failure path also need verification with a device that actually stalls.
PC-originated packets are held until the downstream queue accepts them; cables
not supported by the connected device are deliberately discarded.
