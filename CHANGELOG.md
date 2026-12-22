# Changelog

All notable changes to this project are documented here.

## [Unreleased]

### Added

- Deterministic tests of the limits and failure paths of the protection state: freshness at the exact limit, limit zero and the largest 32-bit values, a fault that wins over stale data, a fault that stays after the cause is gone, a clear refused without fresh data or while the cause is present, repeated clears and a new fault after a clear. Nothing verified on hardware.

### Changed

- README (eight languages) and architecture page brought up to date from the shared sources: microcontrollers chosen by place and the CAN bus.
- The name and e-mail of the author are now in the file headers and in an author section of the README in the eight languages.
- README (eight languages): SYNWAVE-UPDATER added to the related repositories.
- The workflows use the newer pinned versions of the actions they call.

## [0.0.1]

- Repository skeleton: Host-tested protection state that latches faults and treats old telemetry as unknown.
