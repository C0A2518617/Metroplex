# Grocery revision 6 CPU pixel review

The final renderer consumes the exported production meshes, including the actual opaque glyph quads. No text is composited onto the render. Temporary material maps evaluate the shared C++/HLSL wear function; they are renderer buffers, not new game textures. Native DX12 rendering remains unverified here.

## Pixel-driven revision

The initial day-entry image made the blue basket stack read as one tall container. The corrected production mesh adds three thin rim rings and moves the supported basket assembly 1 cm left to preserve clearance. The corrected 32-sample day-entry image shows the three horizontal rims; the integrating coding agent inspected and accepted it before final capture. Both initial and corrected draft JPEGs and their original source identities are retained.

Large red price ink and smaller product names are readable in the entry camera; the banner uses vertical Japanese lettering. Small beige floor tiles remain restrained at full-lot distance and resolve more clearly at maximum zoom. The rear glazed opening and shelf stock add depth. The mikan wrapping is subtle and partially hidden by the price card from the entry camera.

## Historical reproduction

The revision 5 maximum-zoom render under the new adapter and shared material header is byte-identical in decoded RGBA pixels to the preserved before frame. See `revision5-renderer-reproduction.json`. Historical source hashes were preserved, not rewritten.

## Camera and validation limits

Whole-lot uses the closest fit at a fixed chosen manual angle, not the literal zoom stop. Maximum zoom uses the normal perspective camera with terrain-clearance correction and intentionally clips the building. Frames are uncropped. Entry cameras are review cameras. Linux Cycles lighting and transparency approximate native materials and do not establish Windows/DX12 equivalence, city-wide GPU performance, or vertex-corruption resolution.

## Final acceptance evidence

All nine final 32-sample frames passed the strict archive checks with the same 34 source identities and the current exported mesh hashes. Five before/after pairs preserve exactly the camera, resolution, projection and hour. Six old price textures (110–115) are intentionally absent from revision 6 material bindings because production glyph geometry replaces them; every retained texture identity matches.

Final full-resolution maximum zoom, night entry, closing and Compact frames, plus both contact sheets, were inspected. The corrected basket rim remains attached in Compact; Far retains product labels, the banner and tiled frontage. Closing removes outdoor stock and the banner while preserving the interior work light. Closed Near/Far show the shutter and no outdoor sales stock. Static geometry retention is separately verified by equal role-0 triangle counts, not inferred through the opaque shutter. No additional visual defect was identified.

Night images retain visible 32-sample CPU noise under the matched before/after conditions; no denoising or pixel retouch was applied. Original-photo matching is reserved for the parent thread that actually received the photograph.
