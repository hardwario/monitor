# ADR-0472 — `libs/hw/ble` may use QtDBus on Linux

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Matej Strnad (plan 0069, U1)
- **Amends:** ADR-0004 (backend Qt modules: QtCore, QtNetwork, QtBluetooth)

## Context

ADR-0471 needs an `org.bluez.Agent1` object on the system bus. Qt Bluetooth has no API for a pairing agent; the
BlueZ interface is D-Bus. ADR-0004 lists the Qt modules the backend may use and does not name QtDBus.

## Options considered

1. **QtDBus (part of Qt 6.8, LGPLv3, already used internally by Qt Bluetooth's BlueZ backend) (chosen).**
2. libdbus / sd-bus directly (a C API to wrap, a new third-party dependency).
3. A helper process (`bluetoothctl`) driven by the app.

## Decision

Option 1. `Qt6::DBus` is linked **only** by `libs/hw/ble` and **only on Linux** (CMake `if(LINUX)`); the D-Bus code
lives in `libs/hw/ble/src/linux/`. No other backend library uses it. QtGui / QtQuick / QtWidgets stay forbidden in
the backend (ADR-0004 unchanged otherwise).

## Consequences

- The Linux packages (.deb, AppImage) must ship `libQt6DBus` (normally already pulled in by Qt Bluetooth).
- Windows and macOS builds do not change.
