# BLE Density Gauge

> **Status: archived technical prototype.** The gauge UI is implemented, but
> an external Flipper Zero application (`.fap`) cannot access the low-level BLE
> observation APIs required to receive advertisements. The repository is
> preserved as an interface and feasibility study; it is not a working BLE
> density scanner.

BLE Density Gauge explored a privacy-preserving ambient signal: showing nearby
Bluetooth Low Energy activity as an aggregate **System Mass Index**, without
listing devices, storing addresses, or tracking individuals.

## What exists

- a monochrome tachometer-style interface for the Flipper Zero;
- rolling density state and presentation logic;
- an early scanner abstraction;
- source and manifest files that can still be built as a UI prototype.

## Why it is archived

The two points below were read from the source of official firmware 1.5.1
(API 88.2), not measured on a device.

- **Advertisements are out of reach.** The firmware does not export the BLE
  observation commands to external applications: `hci_send_req` is marked as
  not available, and `aci_gap_start_observation_proc` is not in the API table.
  Within the supported API, a `.fap` cannot receive or count advertisements.
- **The signal-strength calls are not shown to work.** What this code actually
  calls, `furi_hal_bt_start_rx` and `furi_hal_bt_get_rssi`, is exported. But the
  firmware itself never calls the first one. Its own receive tests start with a
  different call, read RSSI with the second, and run only with the full BLE
  stack, while the light one ships by default. A failed RSSI read returns 0,
  which the scanner discards, so the gauge would stay at zero.

Working RSSI calls would not turn this into a BLE scanner either. The code
counts RSSI samples above -90 dBm on three frequencies, whatever transmits
there. A steady -85 dBm from any source would already drive the gauge to 100.

The earlier README described the intended scanner behavior in more detail than
the implementation could actually provide. This status replaces that claim
with the narrower, verified one: the repository demonstrates the interaction
concept and UI, not live radio measurement.

## What a real revival would require

A functional implementation would need one of the following:

1. a supported BLE observation API for external applications; or
2. deliberate integration into a firmware build with access to the internal
   BLE stack, accompanied by hardware validation and a clear privacy review.

Until one of those conditions changes, the project remains read-only in spirit
and should not be presented as an installable scanner.

## Build the UI prototype

```bash
python3 -m pip install --upgrade ufbt
ufbt
```

The resulting `.fap`, if the current SDK accepts the sources, demonstrates the
interface only. It does not perform BLE scanning.

## Privacy boundary

The intended design uses aggregate advertisement activity only. It must not
store MAC addresses, expose device lists, infer identities, or claim an exact
device count.

## License

MIT License — see [LICENSE](LICENSE).
