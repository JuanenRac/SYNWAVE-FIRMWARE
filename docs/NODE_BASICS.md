# What every module controller will have

The basics of the controller firmware: settings that are kept, identity and status, signed updates and rollback. They are portable C++17 in `core/`, tried on a PC with a simulated controller (`core/sim_platform.hpp`, `tests/test_basics.cpp`, `tools/module_simulator.cpp`). The chip side (`core/esp32p4/`) is for the Waveshare ESP32-P4-ETH; it is compiled by the build workflow and has not run on a board. How to write it to the board: `docs/FLASHING.md`.

## Settings

| Key | Default | Meaning |
|---|---|---|
| `node_id` | `node-1` | name of the controller: letters, digits, `-` and `_`, up to 32 (the bus address is not a setting) |
| `update_direct` | `0` | `1` accepts a signed package given to the controller |
| `update_github` | `0` | `1` lets the controller take the latest release of this repository |
| `github_owner` | `JuanenRac` | the GitHub account of the releases |
| `ip_address`, `ip_netmask`, `ip_gateway`, `ip_dns` | empty | fixed IPv4 address; empty asks by DHCP |

They are kept twice, with a revision and a SHA-256. A save writes over the older copy, a damaged copy is ignored, and unknown keys are ignored so that an older image still reads them after a rollback.

## Signed update

An image travels with `<image>.sig.json` (schema `synwave-fw-update/1`: component, board, version, size, SHA-256 and an Ed25519 signature of `synwave-fw/1|component|board|version|size|sha256`). The public key is in `core/update_key.hpp`. Nothing is written before the signature holds; the component and the board must be the controller's and the version newer, so an older image is refused; the new image is chosen only when its size and hash match. No update starts while the running image is still to be confirmed, or unless the caller says it is safe: RF inhibited and gates off.

A new image gets one boot: it is kept after its self-test, otherwise it goes back. The previous image can also be chosen on request.

## Images

The workflow `Firmware build (manual)` builds two images of the Waveshare ESP32-P4-ETH, unsigned, one per chip revision family. `tools/module_simulator.cpp` runs the portable core on a PC. On the computer of the maintainer:

```
node tools/sign_firmware.mjs --key /path/outside/update_signing_ed25519.pem <file>
```

## Not there yet

The CAN driver of a chip (the protocol and the nodes exist only simulated, `docs/CAN_BUS.md`), the pins of a module and the limits of each module type. Nothing has been tried on real hardware, and the fast protection does not depend on this code.
