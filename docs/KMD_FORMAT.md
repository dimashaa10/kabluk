# Kabluk Model (KMD) format

KMD is Kabluk's self-contained alias-model format, inspired by Quake MDL. It stores geometry, UV coordinates, triangles, frame animation, skins, effect masks, and model settings in one file. Legacy `.mdl` remains a separate format and continues to use palette-indexed skins.

All multibyte values are little-endian. The current KMD format is version 3. It reuses Quake MDL v6 header, UV, triangle, skin/group, and frame/group records, with truecolor skins, inline effect masks, and float32 pose positions. The engine and Blender add-on accept KMD v3 only.

## Header

The fixed header is 84 bytes, matching the Quake MDL v6 field layout:

| Field | Type |
|---|---|
| Identifier | 4 bytes: ASCII `KMD\\0` |
| Version | `uint32`, value `3` |
| Scale | 3 x `float32` |
| Scale origin | 3 x `float32` |
| Bounding radius | `float32` |
| Eye position | 3 x `float32` |
| Skin count, skin width, skin height | 3 x `int32` |
| Vertex count, triangle count, frame count | 3 x `int32` |
| Sync type | `int32` |
| Model flags | `int32` |
| Size | `float32` |

## Skin records

Skin/group framing follows Quake MDL v6. Each skin starts with `skin_type` (`int32`: 0 single, 1 animated group). Each image payload is prefixed by `channels` (`uint32`): 3 for RGB or 4 for RGBA, followed by exactly `skin_width * skin_height * channels` unsigned bytes in row-major, top-to-bottom order. No palette or color indices are used.

## Embedded effect masks

Immediately after all skin records and before UV records, KMD v3 stores one mask record per top-level skin, in the same order as the header's `skin_count`:

- `mask_flags`: `uint32`; bit 0 means chrome mask follows, bit 1 means reflection mask follows; other bits are reserved and must be zero.
- For each set flag, the mask is `skin_width * skin_height` RGBA pixels (4 bytes/pixel), row-major, top-to-bottom.

Masks share the skin UV space and dimensions. Shaders use the red channel as the mask value. Both masks are optional. Environment images used by chrome and reflection effects continue to use the engine's external asset lookup; only their per-skin UV masks are embedded.

In the Blender add-on, select a skin material and use the **Kabluk KMD Effect Masks** section in Material Properties to choose its Chrome Mask and/or Reflection Mask image. Set mask images to Non-Color. Import assigns embedded masks to these material fields; export writes their RGBA pixels. The exporter also recognizes the image-node labels `KMD Chrome Mask` and `KMD Reflection Mask`.

## UV, triangle, and frame records

After masks come UV records (`onseam`, `s`, `t` as three `int32`s) and triangle records (`faces_front` plus three vertex indices as four `int32`s).

Frame and frame-group headers follow the Quake MDL v6 structure, including the 16-byte frame name. Each KMD v3 pose vertex is exactly **13 bytes**:

| Field | Type |
|---|---|
| Position | 3 x `float32` (x, y, z) |
| Normal | `uint8` Quake alias normal-table index |

The positions are stored in the model's unscaled pose space; the header's scale and scale-origin fields are applied by the engine, as for MDL. Grouped poses use the same 13-byte vertex records after each frame header. Frame/group parsing must not assume each pose ends at a 4-byte-aligned file offset.

## Validation

Readers validate identifiers, the supported version, dimensions, counts, RGB/RGBA channel values, mask flags, frame/skin intervals, index ranges, arithmetic overflow, and payload lengths before accessing data. KMD skin and mask payloads must not pass through palette conversion or player-colormap remapping. A future incompatible layout change requires a new KMD version.
