# ToolHub v1.1

![ToolHub](docs/toolhub-banner.png)

GTA V police lighting automation for ZModeler 3.

**Demo:** [Watch on YouTube](https://youtu.be/Ly2FbsZPdn8)

## Summary

I created Toolhub to address a problem that has affected GTA V emergency vehicle development for years: many of the repetitive processes in ZModeler 3 still have to be done manually.

ZModeler 3 was originally released in the early 2010s. Although it has continued receiving updates, a lot of the workflows used for GTA V vehicle development have never been automated. Since the software is closed-source, developers also cannot simply access the source code and create scripts for everything they want to improve.

To work around this, I started learning reverse engineering and software decompilation so I could better understand how ZModeler works internally. I also connected Ghidra to an MCP setup, which helped speed up the research process and gave me a clearer view of the program’s underlying systems.

Using what I learned, I was able to build tools that automate several parts of the GTA V emergency vehicle development process. Toolhub took roughly a month to create and originally started as a proof of concept to see whether I could build additional software for a program I have used for years.

The project is still open to improvement. If you find a bug, have a feature suggestion, or want to contribute code, feel free to open an issue or submit a pull request.

## Open Source Changes

This GitHub build is the free / open-source ToolHub. Differences from the old paid package:

- **No license key, no activation, no HWID binding** — the plugin loads with no prompt.
- **No license server / paid download links** — build from source with `build.bat`, or use a `ToolHub.zmp` from GitHub Releases if one is published.
- **No paid support requirement** — use GitHub Issues for bugs and questions (optional public Discord if you still run one).
- **Source included** — inspect, modify, and rebuild the plugin yourself.
- Feature set matches the ToolHub workflow (rename, LOD rename, paste, rotations, scaling, carcols colors, etc.) without DRM.

If you still have an old paid install: replace `ToolHub.zmp` with this open-source build. You do **not** need a key, and any old license files under `%AppData%` are unused.

---

## Install

1. Close ZModeler 3 completely.
2. Build with `build.bat` (see [Build from source](#build-from-source)), **or** take `ToolHub.zmp` from a release zip if available.
3. Copy `ToolHub.zmp` into your ZModeler **Plugins** folder.
4. Start ZModeler 3 — ToolHub should load with **no license prompt**.

### Updating from an older version

1. Close ZModeler 3 completely.
2. Replace the old `ToolHub.zmp` with the new one.
3. Reopen ZModeler 3.

No license key is required for open-source builds.

---

## Build from source

1. Install Visual Studio 2022 (C++ workload).
2. Run `build.bat`.
3. Copy the produced `ToolHub.zmp` into your ZModeler `Plugins` folder.

Offsets and HWND scraping are tied to a specific ZModeler / NodesService build — expect breakage after ZModeler updates until RVAs are refreshed.

---

## Keybindings (v1.1)

| Action | Keybind |
|--------|---------|
| Open / minimize ToolHub window | **Ctrl + Shift + X** |
| Paste (ToolHub copy/paste) | **Ctrl + Shift + V** |

> **Note (v1.1):** Paste used to be **Ctrl + V**, which overrode system copy/paste. It is now **Ctrl + Shift + V**.  
> The ToolHub window hotkey used to be **Ctrl + Shift + H**; it is now **Ctrl + Shift + X**.

---

## How to use ToolHub

Open ToolHub with **Ctrl + Shift + X**. The panel has sections you can expand/collapse (Colors, Rotations, Scaling, LODs, etc.). Preferences and section state are remembered between sessions.

### Auto rename sirens (1–32)

Renames selected siren objects into the standard numbered naming scheme (siren 1 through 32). Use this when building lightbars so names match GTA V / ELS-style conventions.

**How to use:** Select the siren objects in ZModeler, then run the auto-rename action from ToolHub.

### Auto LOD rename (LO–4)

Renames LOD levels (for example LO through L4 / LO-4 style naming) so distance models stay consistent with your main model.

**How to use:** Select the LOD objects/meshes, then run LOD rename from ToolHub.

### Copy & paste (Ctrl + Shift + V)

Copies ToolHub-related selection/setup data and pastes it with **Ctrl + Shift + V**. This is separate from normal Windows Ctrl+C / Ctrl+V so it no longer hijacks system paste.

**How to use:** Use ToolHub’s copy action on the source setup, select the target, then press **Ctrl + Shift + V**.

### Auto nesting + parent → dummy convert

Nests selected objects under a parent and can convert a parent into a dummy node for lighting hierarchy work.

**How to use:** Select the objects that should be nested/converted, then run the nesting / parent→dummy tool from ToolHub.

### One-click dummy rotations

Applies common rotation presets to dummies — cardinal directions (N/E/S/W style) and diagonal angles — so light orientations are quick to set.

**How to use:** Select the dummy, then click the rotation preset you need in the Rotations section.

### Auto carcols delta rotation sync

Keeps carcols rotation/delta values in sync with your dummy/light orientation so game lighting matches what you set in ZModeler.

**How to use:** Adjust rotations in ToolHub / on dummies, then use the carcols sync action so carcols stay updated.

### Auto scaling with custom input

Scales selected lights/objects using a custom scale value you enter.

**How to use:** Open the Scaling section, enter your scale, select targets, and apply.

### Carcols Lighting Color Changer (new in 1.1)

Changes lighting colors used with carcols so you can set emergency light colors from ToolHub.

**How to use:** Open the Colors section, pick/adjust the carcols lighting color options, and apply to your selection.

### Collapsible sections (new in 1.1)

Sections such as **Colors**, **Rotations**, **Scaling**, and **LODs** can be collapsed or expanded so the panel stays tidy while you work.

### Preferences memory (new in 1.1)

ToolHub remembers:

- Dark theme toggle on/off  
- Which sections were open or closed  

So the UI comes back the way you left it next time.

### Carcols memory (new in 1.1)

Remembers your selected Carcols toggle button state between sessions.

---

## What’s new in v1.1

### Updated features

- Carcols Lighting Color Changer  
- Collapsible sections (Colors / Rotations / Scaling / LODs)  
- Preferences memory (dark theme + section open/closed state)  
- Carcols memory (selected Carcols toggle)

### Bug fixes

- Ctrl + V no longer overrides all copy/paste on the PC → use **Ctrl + Shift + V**  
- Optimized debug logs for bug reports  
- ToolHub window not always stuck at the top of the screen  
- Window open/minimize keybind changed from Ctrl + Shift + H → **Ctrl + Shift + X**

---

## Tips

- Always fully close ZModeler before replacing `ToolHub.zmp`.
- After updating, open ToolHub with **Ctrl + Shift + X** to confirm the new build loaded.
- For bug reports, include what you clicked, your ZModeler version, and any debug log details ToolHub generated.

---

## Support

- Prefer **GitHub Issues** on this repository for bugs and questions.
- Optional: community Discord if you still maintain one (not required for the open-source build).

---

**ToolHub v1.1** · Open source · File: `ToolHub.zmp`
