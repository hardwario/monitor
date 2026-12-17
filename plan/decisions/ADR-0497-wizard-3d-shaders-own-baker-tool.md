# ADR-0497 — 3D renderer shaders compiled by our own QShaderBaker tool

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11: "Own QShaderBaker tool") (plan [0074](../features/0074-wizard-3d-models.md), D2)

## Context

QRhi (ADR-0496) needs `.qsb` shader packs. Qt's `qsb` command-line tool is GPLv3 and its documentation says
nothing about its output; the `QShaderBaker` class in the Qt Shader Tools library is LGPLv3 / GPLv2.

## Options considered

1. **Qt's `qsb` tool / `qt_add_shaders()`.** Rejected: GPLv3 tool, would need a legal opinion.
2. **Own build tool linking `QShaderBaker`.** Chosen.

## Decision

- A small host tool `hwio-shaderbake` (`tools/shaderbake/`) links `Qt6::ShaderToolsPrivate` (`<rhi/qshaderbaker.h>`) and bakes each shader for
  SPIR-V 1.0, GLSL 100 es / 120 / 150, HLSL 50 and MSL 12 (the backends Qt Quick 6.8 uses).
- CMake runs it at build time; `.qsb` files are generated into the build tree, never committed.
- `qsb` and `qt_add_shaders()` are not used.

## Consequences

- `QShaderBaker` is a Qt private API without a binary-compatibility promise; the tool is reviewed at every Qt
  upgrade.
- Qt Shader Tools is added to the Qt install (developer docs, `aqtinstall` in CI) on all three platforms.
- When cross-compiling, the tool must be built for the host.
