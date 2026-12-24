# Kabluk Model (KMD) format — v1

KMD is Kabluk's own self-contained alias-model format, inspired by Quake MDL. It stores geometry, UV coordinates, triangles, frame animation, skin images, and model settings in one file. It is not an MDL wrapper: legacy `.mdl` remains a separate format and continues to use its existing palette-indexed skin encoding.

All multibyte values use little-endian byte order. KMD v1 intentionally reuses Quake MDL v6's model header, geometry records, UV records, triangle records, skin/frame grouping, and compact pose vertex records. The differences are a distinct file identifier/version and truecolor skin payloads.

## Header

The fixed header is 84 bytes, matching the Quake MDL v6 field layout:

| Field | Type |
|---|---|
| Identifier | 4 bytes: ASCII `KMD\0` |
| Version | `uint32`, value `1` |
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

Skin/group framing follows Quake MDL v6. Each skin begins with `skin_type` (`int32`: 0 single image, 1 animated group). Groups contain a count and frame intervals as in MDL. Immediately before each image's pixel bytes, KMD adds `channels` (`uint32`): 3 means RGB; 4 means RGBA. Pixels are unsigned 8-bit channels in row-major, top-to-bottom order. The payload length is exactly `skin_width * skin_height * channels` bytes. Palettes and color indices are not used.

KMD v1 writer currently emits RGBA; the reader accepts both RGB and RGBA. Animated skin groups use the same channel marker for each contained image.

## Remaining records

After skins, UV vertex records (`onseam`, `s`, `t` as three `int32`s), triangle records (`faces_front` plus three vertex indices as four `int32`s), then frames are serialized with Quake MDL v6 record structure. Single and grouped frames use compact Quake alias pose vertices and frame names. This keeps the established Quake animation representation while the skin pixel data is full-color.

## Validation and future changes

Readers must check the identifier/version, positive dimensions and counts, RGB/RGBA channel values, frame/skin interval validity, index ranges, size arithmetic overflow, and complete reads before consuming payloads. KMD uses its own loader path; it must never run the skin bytes through palette conversion or player-color remapping. Changes incompatible with v1 require a version increment.
