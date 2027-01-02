# From a PNG to a rendered frame

**English** · [简体中文](ARCHITECTURE.zh-CN.md)

Where does a character’s sleeve come from? The card stores a clothing choice. The mesh, textures and bones can live in several other files. Follow that choice through KKS-in-C to see how the viewer builds, fits and shades the sleeve.

## 1. Find the selected outfit

The file picker, both libraries and drag-and-drop all reach `open_png` in [viewer.c](../src/viewer.c). The UI inspects the envelope with `card_peek`. A worker does the full decode with `card_read` in [card.c](../src/card.c).

- Walk the PNG chunks through `IEND`, checking lengths and CRCs. The bytes up to that boundary form a preview. The following bytes identify the card family and version.
- For a KKS character, read the MessagePack block directory. Offsets are relative to its payload. `Custom` describes appearance, `Coordinate` supplies outfit slots, `Status.coordinateType` selects the initial one, and `KKEx` can provide mod redirects and overrides.
- A standalone outfit PNG stores one length-prefixed coordinate and may carry its own `KKEx` block. The worker keeps both cards mapped until it has finished assembling the character.
- [data.h](../src/data.h) represents a read cursor as a pointer and a remaining length. Copies of `Bytes` can walk the same storage independently. A `Value` can still point into the mapped file, so the worker finishes assembly before closing that file.

A sleeve starts here as part of a clothing selection. The PNG pixels are used only for previews.

## 2. Resolve a part, then an object

In [actor.c](../src/actor.c), `piece` asks [resolve.c](../src/resolve.c) whether the selected ID has a redirect. Keep three different kinds of identity separate.

| Scope | Key | Lookup |
| --- | --- | --- |
| Card | Category, slot and property path | `redirect` distinguishes outfits and accessory slots. |
| Installation | Stock list or mod GUID and list row | [catalog.c](../src/catalog.c) supplies stock entries. `mount_part` locates the zipmod and reads its CSV for the bundle path and prefab name. A mod can refer to a stock bundle by exact path. |
| Serialized file | File ID and path ID | `linked_object` resolves the file first. File ID zero means the current file. A nonzero ID indexes that file's external table. Look up the path ID in the resulting owner. |

[mods.c](../src/mods.c) and [index.c](../src/index.c) cache archive metadata so unchanged packages can reuse their records. [bundle.c](../src/bundle.c) reserves a contiguous address range for the decoded UnityFS stream and expands blocks on demand. A mesh can span two compressed blocks while the reader still sees one bounded byte range. [unity.c](../src/unity.c) pairs that range with the serialized type tree to read fields.

The block table supplies both the codec and the output size. The reader handles raw blocks, LZ4 and [LZMA1](../src/lzma.c). Check this step when an entire piece is missing, even if its list entry and bundle are present.

## 3. Fit the sleeve to the character

[prefab.c](../src/prefab.c) walks the transform hierarchy. `join` in [actor.c](../src/actor.c) maps local joints to actor indices. A garment can share the arm rig while keeping extra cloth joints. [mesh.c](../src/mesh.c) reads indices, vertex attributes, weights and mesh-specific bind matrices.

Some hairstyles use the same accessory categories as clothing details. During a fitting, `attach_accessories` follows each socket’s ancestors to identify head attachments. It builds these with the character’s own redirects and material settings, then switches to the outfit card for garments and body accessories. Each file keeps its original slot numbers for lookups. The viewer gives their visibility controls separate IDs so hiding a necklace in slot 0 leaves a hairstyle in slot 0 alone.

The body and head must assemble successfully. Each garment is optional. A missing sleeve should yield a part diagnostic while the rest of the outfit remains usable. Once the available layers are known, the viewer applies supported shape curves, clothing-dependent adjustments, overlays and bone edits. See [shape.c](../src/shape.c), [custom.c](../src/custom.c) and [editor.c](../src/editor.c).

### Where does the sleeve get its color?

For a dyeable fabric, [actor.c](../src/actor.c) resolves up to three prints in the selected outfit. Each print has its own color and UV transform. The [toon shader](../shaders/toon.hlsl) applies the red, green and blue mask channels in order. On a yellow part of the mask, green covers red. Multiplying the two dyes there could turn an orange panel almost black.

An artist can also supply a finished image. [editor.c](../src/editor.c) keeps explicit material tints and custom masks separate from the outfit dyes so it can avoid tinting that image twice. If the color looks right but the folds look wrong, check the detail map and the normal map's channel layout. Some clothing maps store the horizontal slope in alpha.

### What happens if you pick another card?

[loader.c](../src/loader.c) keeps one active load and one replaceable pending request. Each selection advances a serial. `poll_result` joins the finished worker and drops stale results. `render_model` builds a replacement GPU model separately. Only after that succeeds does `swap` replace the active CPU actor. A failed upload leaves the previous character on screen.

## 4. Animate and draw

1. [clip.c](../src/clip.c) restores local rest transforms before sampling the selected clip. The default pose uses the rest transforms. [motion.c](../src/motion.c) handles eyes and secondary motion. A pose cut resets the particle history so a sudden change of anchors cannot turn into a velocity spike.
2. [render.c](../src/render.c) packs a palette in mesh order. Each entry multiplies the joint’s world matrix by the mesh’s inverse bind matrix (`mm(a->bones[b.joint].world, b.bind)`). [skin.hlsl](../shaders/skin.hlsl) skins the original controls first. For supported curved patches it interpolates the posed corners, preserving each corner's bone influences.
3. [toon.hlsl](../shaders/toon.hlsl) shades the surface and writes a second buffer with relative depth and material hints. The C uploader and HLSL share [the material field list](../shaders/material_fields.inc). Depth-writing and blended passes sort independently. Reversed depth pairs a zero clear with a greater-or-equal test.
4. [bloom.hlsl](../shaders/bloom.hlsl) extracts and filters bright regions. [finish.hlsl](../shaders/finish.hlsl) uses the second buffer for contact shading, combines glow and applies the available color lookup table. [edge.hlsl](../shaders/edge.hlsl) filters the foreground before adding the background. The menu is drawn last.

The scene uses half-float buffers and up to 4× MSAA. Final output is SDR. Lighting, cloth contacts and bounded surface refinement are local approximations. The viewer reads supported serialized fields without executing plugin code.

## Debug a mismatch

| Symptom | First place to look |
| --- | --- |
| Sleeve absent in one outfit | Check `Part details`, then `redirect`, `mount_part` and layer visibility. |
| Sleeve present but detached | Follow the parent mapping through `join` and the mesh binding through `palette`. |
| Stable in T-pose, jumps when switching poses | Inspect `tick`, contact constraints and particle reset. |
| Shape matches, color differs | Check the texture owner and material overrides, then compare individual shading channels. |

[Build and test](BUILD.md) describes the CPU probes and GPU comparisons for these checks.
