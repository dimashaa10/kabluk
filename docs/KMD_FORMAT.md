# Kabluk Model (KMD) format

KMD is Kabluk's self-contained alias-model format, inspired by Quake MDL. It stores geometry, UV coordinates, triangles, frame animation, skins, effect masks, and model settings in one file. Legacy `.mdl` remains a separate format and continues to use palette-indexed skins.

All multibyte values are little-endian. KMD reuses Quake MDL v6 header fields, geometry records, UV records, triangle records, skin/frame grouping, and compact pose vertices. KMD has its own identifier and version, truecolor skins, and (since v2) embedded chrome/reflection UV masks.

## Header

The fixed header is 84 bytes, matching the Quake MDL v6 field layout:

| Field | Type |
|---|---|
| Identifier | 4 bytes: ASCII `KMD\0` |
| Version | `uint32`, value `1` or `2` |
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

Skin/group framing follows Quake MDL v6. Each skin starts with `skin_type` (`int32`: 0 single, 1 animated group). Each image payload is prefixed by `channels` (`uint32`): 3 for RGB or 4 for RGBA, followed by exactly `skin_width * skin_height * channels` unsigned bytes in row-major, top-to-bottom order. No color palette or indices are used.

## Embedded effect masks (v2)

KMD v2 adds a mask section immediately after all skin records and before UV records. It has one record per top-level skin, in the same order as the header's `skin_count`:

- `mask_flags`: `uint32`; bit 0 means chrome mask follows, bit 1 means reflection mask follows; other bits are reserved and must be zero.
- For each set flag, the mask is `skin_width * skin_height` RGBA pixels (4 bytes/pixel), row-major, top-to-bottom.

Masks share the skin UV space and dimensions. Shaders use the red channel as the mask value. Both masks are optional. KMD v1 has no mask section and remains supported. Environment images used by the chrome and reflection effects continue to be loaded by the engine's existing external asset lookup; only the per-skin UV masks are embedded.

In the Blender add-on, select a skin material and use the **Kabluk KMD Effect Masks** section in Material Properties to choose its Chrome Mask and/or Reflection Mask image. Set mask images to Non-Color. Import assigns embedded masks to these material fields; export writes their RGBA pixels into v2. The exporter still recognizes the legacy image-node labels `KMD Chrome Mask` and `KMD Reflection Mask`.

## Remaining records

After the v2 mask section (or directly after skins in v1) come the UV records (`onseam`, `s`, `t` as three `int32`s), triangle records (`faces_front` plus three vertex indices as four `int32`s), and frames in Quake MDL v6 record structure. Single and grouped frames use compact Quake alias pose vertices and frame names.

## Validation

Readers must validate identifiers, versions, dimensions, counts, RGB/RGBA channel values, mask flags, frame/skin intervals, index ranges, arithmetic overflow, and payload lengths before accessing data. KMD skin and mask payloads must not pass through palette conversion or player-colormap remapping. Incompatible layout changes require a new version.
