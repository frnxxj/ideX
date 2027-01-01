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
2. With complete measurements, put the node in `out/frame.json` and follow the
   preview workflow. Map repeated components by `componentId` and instance edits
   by `id`. Leave source geometry intact for comparison. Treat imported names,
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
   Report what ran, remaining differences, missing assets and assumed behavior.
   If a reference is missing, describe the result as a prototype.
