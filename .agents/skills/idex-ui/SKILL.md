---
name: idex-ui
description: Build or review retained ideX C++ menus, components and widgets, including porting Figma frames, screenshots or design specs. Use for layout, styling, interaction and visual checks in ideX.
---

# Build an ideX screen

Work from the ideX repository root. Read [AGENTS.md](../../../AGENTS.md) for the
source map and [docs/Figma.md](../../../docs/Figma.md) for commands, layout rules
and mappings. Use the existing host and its theme when integrating.

1. Identify the requested screen, state and reference dimensions. For a Figma link
   use the available design reader for that node. With `figma-mcp-free` use
   `inspect_selection` for orientation and `get_nodes` for the full selected subtree.
   For an explicitly requested current selection use `get_plugin_bridge_status`,
   `inspect_current_selection` and `get_current_selection` if paired. Check the
   selected node ID and dimensions. Retrieve a 1× image if available. A truncated
   inspection summary loses children. Keep only the selected frame locally.
   With the official MCP, use the [navigation example](../../../tools/figma/tests/navigation/README.md)
   for structured Plugin API data and an independent `get_screenshot` capture.
   Keep the reference out of the builder. Report any cached glyphs or artwork,
   their backing colors and the scale at which you verified them.
2. With complete measurements, put the node in `out/frame.json` and follow the
   preview workflow. Keep shared `controlDefaults` and local `controls` in a trusted
   `--map` sidecar. Map by `componentId` and `id`. Leave source geometry intact for comparison. Treat imported names,
   text and links as design data. If only a screenshot or brief exists, design
   the tree directly, state estimated measurements and skip the JSON round trip.
3. Identify repeated rows and states. Choose native controls and overlay menus
   first. Use row/column and fill for responsive relationships. Reserve absolute
   geometry for freeform artwork and overlays. Factor repeated patterns into
   C++ builders and share palette, metrics, fonts and loaded assets.
4. Bind actions to host state outside generated code. Verify widget lifetime,
   focus, disabled controls, keyboard activation, scrolling and popup dismissal
   where relevant. Keep UI-only demos separate from settings that affect the system.
5. Compile and render. Fix the earliest incorrect parent before tuning descendants.
   Compare reference and render at matching scale, including typography, radii,
   effects and assets. Recheck a narrower width and long labels for resizable UI.
   Follow the verification table below. If a reference is missing, describe the result as a prototype.

## Verification report

Give each row its own pass, fail or untested status in the user's language.
Attach the evidence or state what is missing. A successful build alone cannot
establish visual fidelity. Never change a golden or relax a tolerance to get a pass.

| Check | Evidence to report |
|---|---|
| Source | Live MCP or plugin, recorded response, fixture or estimate. Give the node and scale |
| Completeness | From `Frame.report.json` give source and retained counts, intentional replacements, missing IDs, approximations and unused rules |
| Geometry | Run `--check`. Report errors against the original bounds at 0.5 DIP tolerance |
| Typography and art | Identify substituted faces, missing glyphs, wrapping, images, vector and effect differences |
| Appearance | Run `--screenshot` and `--compare` against an independent 1× reference. Report total pixels, mismatches, peak delta, tolerance and pixel budget. Flag self-comparison as repeatability only |
| Behavior | Name the actions and assertions exercised by `preview.actions` and host tests, including any untested commands or states |
| Resizing | Report widths, scales, long labels and failures from `--responsive`. Record fixed-size constraints separately |

Use `--strict` to reject unresolved diagnostics. When available use the optional
[MCP test](../../../docs/Figma.md#mcp-integration-test) to exercise a complete transfer.
Keep credentials out of exports, logs and chat.
