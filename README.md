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
follow the Linux kernel's `quirks-table.h` entries. The SC-8850 host-side
profile has six cables in each direction, while its PC-facing profile exposes
six outputs and three inputs. Downstream input cables 4 and 5 map to PC input
cables 0 and 1. The third input is displayed as unidentified and has no mapped
downstream cable yet.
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
SCL to GP29, and SDA to GP28. The display shows the downstream device, MIDI
ready state, and PC-facing input/output cable counts. UM-1 shows separate I1
and O1 indicators. SC-8850 shows three inputs and six outputs, labeled I1/I2/I3
and PA, PB, PC, PD, 01, 02. An indicator briefly lights when a packet passes
in its direction. UM-1 IDs `0582:0009` and `0582:0052` are both shown as UM-1.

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
page startup transfers and 16-column incremental updates. The USB descriptor
test checks dynamic input/output cable counts, descriptor lengths, endpoint
jack associations, and MIDI port string descriptors. The PC profile test
checks UM-1 cable counts and SC-8850 input-cable remapping:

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
interface is diagnostic. The adapter waits for a downstream USB device before
connecting to the PC. It builds the PC-facing MIDI descriptor from the
detected device profile, so a one-cable UM-1 exposes one MIDI IN and one MIDI
OUT, while SC-8850 exposes three inputs and six outputs. SC-8850 downstream
input cables 4 and 5 map to PC input cables 0 and 1; packets on other
downstream input cables are dropped and logged with their cable number.
SC-8850 output strings name PART A-D and MIDI OUT 1/2; input strings name
MIDI IN 1/2. When the downstream profile changes, the PC USB connection is
briefly reset so Windows can enumerate the updated descriptor. A
profile-specific USB serial string gives Windows a separate device instance
for the SC-8850 and UM-1 descriptor layouts. The serial suffix is advanced
when the descriptor layout changes so Windows refreshes the cached profile.

## Hardware verification sequence

1. Check the Type-A VBUS wiring and actual current on this board revision.
2. Connect SC-8850 to Type-A, power the adapter, and then connect Type-C to the
   PC. Confirm one USB device with CDC, three MIDI IN ports, and six MIDI OUT
   ports appears. The third input is labeled as unidentified.
3. Open the CDC diagnostic port and confirm the downstream host still reports
   interface 2, six input/output cables, and the same endpoint values.
4. Send MIDI into SC-8850 MIDI IN 1 and 2 and check reception on the two PC
   MIDI IN ports. Confirm unsupported cable drops are logged with their cable
   number.
5. Check PC MIDI OUT 1-6 against PART A-D and MIDI OUT 1/2. Repeat with UM-1
   and confirm its one input and one output remain unchanged.

For a STALL, the Host driver sends the standard `CLEAR_FEATURE(ENDPOINT_HALT)`
request. After it succeeds, the PIO-USB endpoint is closed and reopened to
reset its data toggle before transfers resume. The clear request is retried up
to three times; an endpoint remains blocked if recovery fails and needs a
device reconnect. Other transfer failures are retried while retaining queued
MIDI packets.

## Hardware verification status (2026-12-31)

Confirmed on the Spotpear RP2350-USB-A with SC-8850 connected at adapter
startup:

- Before the current profile update, Windows enumerated the adapter with six
  MIDI ports and a CDC diagnostic port.
- PIO-USB enumerates SC-8850 (`0582:0003`). The Host driver opens interface 2
  with six input and six output cables (`IN=81`, `OUT=01`).
- MIDI data transfer and sound output were confirmed by the user.

Still unverified: the current SC-8850 three-input/six-output descriptor, input
cable remapping, reception from physical MIDI IN 1/2, Windows port naming,
long SysEx, Type-A VBUS/current, and STALL recovery. Hot-plug
remains limited by the board's D+ pull-up described above; the confirmed
working setup connected SC-8850 before powering/reconnecting the adapter.
PC-originated packets are held until the downstream queue accepts them; cables
not supported by the connected device are deliberately discarded.
