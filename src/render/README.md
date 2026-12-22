<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# render — photorealistic CPU path tracer

Module `fos::render` (deps: `fos::core`, `fos::geometry`, `fos::domain`, `Threads`; **no Qt**). Presentation
only: it never changes the model. The desktop app's **Render** tab (`app/src/gui/render_workspace.*`,
view-model `app/render_setup.hpp`: room solids and the per-material overrides stored in the project under `renderMaterials`, applied through `AppearanceOverride`) drives it from the current 3D camera.

| Header | Content |
|---|---|
| `vec.hpp` | float vectors, sRGB transfer, ONB, PCG32 RNG |
| `appearance.hpp` | `Finish`, `TextureKind`, `Appearance`, `AppearanceOverride`, `appearanceFor(Material)` (keyword **heuristic**, English and Ukrainian names, any letter case), edge-band / raw-edge appearance, file keys |
| `texture.hpp` | procedural textures (wood grain along u = part grain, stone, marble, concrete, brick, tiles), no assets |
| `surface_image.hpp` | image textures from decoded pixels: real size in mm, grain = the picture's longer side along u, repeat / mirrored repeat, bilinear + area-averaged mips (trilinear) |
| `bvh.hpp` | binned-SAH BVH, closest-hit with accept filter, any-hit occlusion with visitor |
| `scene.hpp` | `buildScene(Model, SceneOptions)`: boxes, contoured parts (outline + cut-outs extruded) and bent panels (`domain::bentPartMesh`, texture along the developed length), per-face u/v in mm, edge bands, bar-handle stand-ins, room solids (`ExtraSolid`, `RoomFinish`; the app builds them from the project's room in `render_setup.hpp`), ground slab |
| `camera.hpp` | perspective camera (pinhole; thin lens when `apertureMm > 0`, off by default) |
| `lighting.hpp` | presets Day / Evening / Studio: analytic sky gradient + sun (0.5° cone → soft shadows), ceiling panel, LED strips under wall cabinets, studio soft boxes |
| `image.hpp` | ACES (Narkowicz fit) + exposure + sRGB; edge-aware à-trous denoiser (heuristic, demodulated by albedo) |
| `renderer.hpp` | `Renderer`: progressive, 32 px tiles, own thread pool, deterministic per (pixel, sample), `start/stop/requestStop/renderPasses/snapshot`; resolution presets HD / Full HD / 4K |

Integrator: unidirectional path tracing with next-event estimation for the sun and area lights (diffuse lobe),
GGX-sampled clear coat (Fresnel-weighted lobe choice) for melamine / lacquer / wood, GGX conductors (brushed =
anisotropic along u), smooth dielectric glass (exact Fresnel, refraction, tint); shadow rays pass through glass
(thin-pane approximation). Russian roulette from bounce 3, indirect luminance clamp (fireflies). Camera rays see room
walls / ceiling only from the room side, so an outside camera looks into the room ("dollhouse" view).

Limitations: image textures are flat colour (no bump/normal/roughness maps), board materials only, sky is
not importance-sampled (indoor daylight through windows converges slowly; the ceiling panel fills), no MIS (glossy
highlights of small lights are noisy at low sample counts), operations (holes, grooves) are not modelled, only bar
handles of the hardware are drawn. Profile parts are drawn with their section's colour; finish and texture
are guessed from the section's name, material and finish text (aluminium and steel look metallic).
