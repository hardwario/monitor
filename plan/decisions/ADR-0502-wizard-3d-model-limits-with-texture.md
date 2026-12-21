# ADR-0502 — 3D model limits with a base-colour texture

- **Status:** Accepted
- **Date:** 2026-12-11
- **Decided by:** Matej Strnad (2026-12-11, plan [0074](../features/0074-wizard-3d-models.md) D9: "one base-colour
  texture per material"). Amends the limits of ADR-0498; the 3 MB file budget is unchanged.

## Context

With one base-colour texture per material (D9) each vertex also carries texture coordinates (32 bytes instead of
24) and the file holds PNG images. ADR-0498's 120 000 vertices / 360 000 indices no longer fit the 3 MB budget.

## Options considered

1. **Keep the vertex limits, raise the file budget.** Rejected: D3 chose 3 MB.
2. **Lower the vertex limits to fit 3 MB with UVs.** Chosen.

## Decision

`loadGltfModel` rejects: files over 3 MiB; more than 90 000 vertices, 270 000 indices, 512 nodes, 1 024 primitives,
64 materials; more than 4 PNG images, each over 1 MiB or over 2048 × 4096 pixels (no side over 4096); names over
128 bytes; any external `uri`; required extensions. Camera limits: pitch ±80°, distance 0.03–0.6 m, fovY 5–90°.

## Consequences

The CHESTER-M model (14 176 vertices, one 1839 × 2627 texture) is well inside; denser models need decimation.
