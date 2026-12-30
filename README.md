# Pico MIDI Adapter

RP2350-USB-A prototype for a USB MIDI bridge. The current firmware is a
Phase 2 probe: the native USB controller exposes one CDC diagnostic interface
and one bidirectional USB-MIDI interface to the PC. PIO-USB on GPIO 12/13
enumerates one downstream USB device and reports its VID/PID over CDC.

This firmware does not yet open downstream MIDI endpoints or route MIDI data.
TinyUSB 0.18.0 in Pico SDK 2.2.0 has a MIDI device class, but no MIDI host
class, so that layer is a separate implementation task.

## Build environment

- Pico SDK: 2.2.0
- TinyUSB: the SDK submodule at 0.18.0
- Pico-PIO-USB: 0.7.2, commit `3c1eec341a5232640e4c00628b889b641af34b28`
- Board target: `waveshare_rp2350_usb_a` (`rp2350-arm-s`), matching the
  RP2350-USB-A schematic linked by Spotpear
- PIO-USB D+: GPIO 12; D- is GPIO 13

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

The PC-side VID/PID (`CAFE:4067`) is for this probe only. The CDC interface is
diagnostic; the MIDI interface is a basic single-cable endpoint pair and is
not the final SC-8850/UM-1 descriptor layout.

## Phase 2 test sequence

1. Connect Type-C to the PC and confirm one USB device with CDC and MIDI
   interfaces appears.
2. Open the CDC diagnostic port, then connect one downstream USB device to
   Type-A. Confirm its VID/PID is printed.
3. Unplug and reconnect the downstream device. Confirm removal and re-mount
   messages without disconnecting the PC-side device.
4. Test the MIDI interface separately with a MIDI application. No data should
   be expected to pass through yet.

The firmware build has been checked. Hardware enumeration, port naming,
MIDI transfer, VBUS current, and repeated hot-plug behavior still require
physical-device verification.
