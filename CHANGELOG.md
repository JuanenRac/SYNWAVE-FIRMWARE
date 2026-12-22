# Changelog

All notable changes to this project are documented here.

## [Unreleased]

### Added

- Basics of the module controllers in `core/`: settings kept in two checked copies, identity and status as JSON, signed updates (Ed25519) by direct package or from GitHub releases, both off by default and only with the RF declared inhibited, and rollback of an image that is not confirmed. Signing tool (`tools/sign_firmware.mjs`) and a simulated controller (`tools/module_simulator.cpp`). Tried only on a PC; `docs/NODE_BASICS.md`.
- Build workflow that packs the simulated controller unsigned (the microcontroller is not chosen).
- Deterministic tests of the limits and failure paths of the protection state: freshness at the exact limit, limit zero and the largest 32-bit values, a fault that wins over stale data, a fault that stays after the cause is gone, a clear refused without fresh data or while the cause is present, repeated clears and a new fault after a clear. Nothing verified on hardware.

### Changed

- The name and e-mail of the author are now in the file headers and in an author section of the README in the eight languages.
- README (eight languages): SYNWAVE-UPDATER added to the related repositories.
- The workflows use the newer pinned versions of the actions they call.

## [0.0.1]

- Repository skeleton: Host-tested protection state that latches faults and treats old telemetry as unknown.
