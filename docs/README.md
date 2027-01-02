# KKS-in-C · Viewer guide

**English** · [简体中文](README.zh-CN.md)

KKS-in-C runs offline on **Windows x64** with a Vulkan or Direct3D 12 driver. The viewer reads a local Koikatsu Sunshine (KKS) installation. Keep the game, cards and mods in place. You do not need to start the game or install a plugin.

## Open your first character

1. Extract the portable ZIP to its own writable folder and start `KKS-in-C.exe`. The language button is in the upper right of both start screens and in the right-click menu.
2. Click **Choose KKS folder** or drop the folder containing `abdata` onto the window. Select the parent of `abdata`, one level above it.
3. Drop an original character PNG or click **Open card**. For a first check, try a card from `DefaultData/chara/female`. Stock cards can open while the mod index builds in the background. Press **Esc** to cancel a load.
4. **Library** shows only the folders and cards in the current directory. Enter a folder to search it. Switch between user and default data at the bottom of the library.

A PNG that still looks right in an image viewer may have lost its character data. Use the original file. Re-encoding, screenshots and some messaging apps discard the bytes after the image.

## Controls

| Input | Action |
| --- | --- |
| Left drag / right drag / wheel | Orbit / pan / zoom |
| Double-click the scene | Restore camera position and field of view |
| **Camera & light → Stretch on resize** | Stretch the scene horizontally or vertically as you resize the window. Menus keep their shape. Turn it off to restore normal proportions. Off by default at startup. |
| Right click without dragging | Toggle the menu. Selections leave it open. Use the upper-left arrow to go back. |
| Drag the menu header / scroll a list | Move the menu / browse its entries |
| Move without pressing a button | Brush dynamic hair and fabric when physics is on. Menus, libraries and drags suspend this input. |
| **1–9** with a character open | Select a saved outfit by number |
| **F2** / **F3** with a character open | Browse characters / outfits |
| **O** / **R** with a character open | Choose a card / change the KKS folder |
| In a library | Type to filter, **Tab** to switch roots, **F5** to refresh, wheel to change pages |

## Outfits and poses

- **Outfits** starts with the character’s saved selection. To try on a separate outfit, drop its original PNG onto the open character, choose **Outfits → Try outfit card…**, or press **F3** to browse `UserData/coordinate` and `DefaultData/coordinate`. Choose **Restore outfit** to return to the previous slot, or select any saved outfit to end the fitting.
- **A fitting changes garments and body accessories.** Some characters store their entire hairstyle in accessory slots. The viewer keeps everything attached to the character’s head and skips head items such as hats and wigs from the outfit card.
- **Clothing state** changes all layers or cycles one at a time. Half-dressed variants require support in the garment. **Accessories** lists the character’s accessories and outfit items separately, even when they use the same slot number.
- **Motion & expressions** opens with **Default pose** (T-pose). **Basic poses** lists the locally available standing presets from 00 to 39. Switching poses is immediate. Changing outfits on the same character keeps the pose. Blink and eye expressions depend on the head's morph targets.
- **Camera & light** adjusts field of view, brightness and background color. The background starts at `#36393F` each session. The viewer reads supported toon and outline settings from `UserData/config/system.xml` when available.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Folder rejected | The selected root needs `abdata/chara/oo_base.unity3d` and `abdata/list/characustom`. |
| A card fails or the previous character stays on screen | Try a stock card first. Check for missing head or body dependencies, then try another saved outfit if offered. |
| Missing clothing or unexpected colors | Look in **Part details** for missing items, duplicate mod IDs, texture reductions and applied overrides. Check the versions of the local zipmods. Empty or unreadable clothing slots can leave the body visible. |
| Slow first open | Building the first archive index can take several minutes on a hard drive. A writable viewer folder lets the next run reuse it. |

The primary target is the standard female KKS rig. Support for older KK/SP layouts, custom heads, cross-bundle references, plugin-authored fields, transparency and collisions varies by asset. Male rigs are unsupported. Custom shaders and complex layers can differ from CharaStudio.

### Which card data is supported?

The viewer reads selected fields saved by the tools below. The numbers describe the **data format** in the card. You do not need to run any of these plugins.

| Saved data | Fields used by the viewer |
| --- | --- |
| ABMX v2, Pushup v0 | Bone adjustments and garment-dependent body settings |
| MaterialEditor v0/v1 | Supported material copies, texture replacements, colors, numeric properties and renderer settings |
| KSOX v2, KCOX v1/v2 | Skin overlays, clothing textures and coverage masks for the selected outfit |
| EyeControl v0, HairAccessoryCustomizer v0 | Eye opening, blink settings and supported hair accessory lengths |
| DynamicBoneEditor v0 | Accessory edits that match an existing dynamic chain |
| Standalone outfit KKEx v3 | Supported clothing and accessory redirects, material edits and overlays |

The decoded texture budget per character is 256, 512 or 768 MiB depending on system RAM. Some large images may be reduced. Switching outfits also needs memory for the previous character, temporary uploads and GPU resources.

## Local data

The viewer never writes back to cards, mods or the game. Next to the executable, `viewer.local.ini` stores the root and `viewer.local.index` caches archive metadata. The INI files with the suffixes `.recent`, `.outfit` and `.language` remember the last character, outfit and language, respectively. Close the app and remove these `viewer.local.*` files to reset. They can contain local paths. Keep them private.

No game assets are supplied. Use only assets you have lawfully acquired. See the [source credits and licenses](https://github.com/expldfsh/KKS-in-C/blob/main/SOURCES.md), also included as `SOURCES.md` in the portable ZIP.
