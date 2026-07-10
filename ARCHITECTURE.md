# SpaceEngine (C++/OpenGL) — Architecture

A from-scratch, dependency-free recreation of the *seamless-scale* idea behind
[SpaceEngine](https://spaceengine.org): fly continuously from a galaxy, into a
star system, down to a planet's surface, with **no loading screens and no
precision breakdown**. Native C++20 + raw Win32 + OpenGL 4.x core. No GLFW, no
GLEW, no GLM — the window, the GL loader, and the math are all hand-written.

## The core problem: scale

The observable universe spans ~27 orders of magnitude (1 m of planetary detail
up to ~1e26 m of cosmic structure). A 32-bit float (the GPU's native type) holds
~7 significant digits; a 64-bit double (CPU) holds ~16. **No single linear
coordinate system can represent meter-scale detail next to a planet that sits
light-years from the origin** — subtracting two huge, nearly-equal doubles
(camera vs. a nearby surface point) annihilates the low-order bits
(*catastrophic cancellation*).

## The solution (three cooperating techniques)

1. **Hierarchical reference frames** — [`scene/scenegraph.*`](src/scene/scenegraph.h)
   Every body stores its position **relative to its parent** (moon→planet→star→
   galaxy). Each individual offset is small, so f64 holds it precisely. To get
   one body relative to another we walk to their **Lowest Common Ancestor** and
   difference there; the only large-magnitude subtraction happens between
   genuinely distant frames — exactly where sub-meter precision is irrelevant.
   *Precision is automatically high wherever the camera actually is.*

2. **Camera-relative (floating-origin) rendering** — [`gfx/camera.*`](src/gfx/camera.h), [`gfx/renderer.cpp`](src/gfx/renderer.cpp)
   The view matrix is **rotation-only**. Each frame, every body's position
   relative to the camera is computed in f64 (via the scene graph) and only the
   small relative offset is cast to f32 for the GPU. The camera "rebases" its
   reference frame to the nearest body every frame, keeping working coordinates
   tiny.

3. **Logarithmic depth buffer** — [`gfx/glsl_common.h`](src/gfx/glsl_common.h)
   A normal depth buffer cannot span 0.1 m to 1e22 m. Every vertex shader calls
   `se_applyLogDepth(clip, FC)` with `FC = 2 / log2(far + 1)`, distributing
   precision logarithmically so near and far coexist without z-fighting.

This is validated headlessly in [`tools/test_core.cpp`](tools/test_core.cpp):
at 27 ly from the origin a 1 m offset survives to ~1e-6 m via the scene graph,
while naive absolute subtraction loses the entire meter.

## Module map

```
src/
  core/        math.h (f64/f32 vec/mat/quat), input.h
  platform/    window_win32.* (Win32 + WGL core context), gl_loader.* (runtime GL)
  gfx/         gl.* (shader/program), mesh.* (cube-sphere/uv-sphere/circle),
               camera.* (f64 6DOF + rebasing), render_context.h,
               glsl_common.h (log-depth + conventions), renderer.* (frame orchestration)
  scene/       scenegraph.* (hierarchical f64 frames + LCA relative resolve)
  procedural/  rng.h (SplitMix64), noise.* (Perlin fBm), blackbody.* (star colour)
  universe/    astro.h (constants), orbit.* (Kepler),
               galaxy.* (five morphologies: spiral/barred/elliptical/irregular/lenticular),
               star_octree.* (spatial index over the catalogue: NN + frustum cull),
               universe.* (galaxy field + two-level generate-on-approach LOD),
               system.* (procedural star + planets + moons),
               gasgiant.* (gas-giant atmosphere physics: adiabatic P/T/density vs
                           depth + layer classification + crush depth, for diving)
  render/      starfield, galaxy_glow_render (diffuse bulge + arm haze),
               galaxy_sprite_render (distant-galaxy billboard field, by morphology),
               nebula_render (interstellar gas), star_render,
               planet_render (+atmosphere), ring_render (gas-giant rings),
               gasdive_render (full-screen descent veil when inside a gas giant),
               asteroid_render (belts), orbit_render, reticle
  main.cpp     scene setup + main loop + navigation + title-bar telemetry HUD
tools/         test_core.cpp (headless precision/sim tests), diag_gl.cpp (GL probe)
```

## Rendering conventions (every shader obeys these)

- Vertex positions handed to the GPU are **camera-relative meters (f32)**.
- View is rotation-only; translation is the per-object camera-relative offset.
- After `gl_Position = u_viewProj * vec4(camRel, 1.0)`, call
  `se_applyLogDepth(gl_Position, u_logDepthFC)`.
- Geometry is drawn **double-sided** (no back-face culling) in this milestone —
  except the atmosphere shell, which rasterizes far faces only: its raymarch
  covers the full camera→shell path per pixel, so double-sided drawing would
  add the in-scatter twice (see `planet_render.cpp`).

## What works now

- Seamless galaxy → system → planet traversal with f64 floating origin + log depth.
- Procedural spiral galaxy: blackbody-coloured stars with a steep luminosity
  power-law (faint majority melts into haze, bright tail resolves to points),
  over a diffuse glow layer — a warm spheroidal bulge and blue-white spiral-arm
  haze — so the galaxy has a luminous body, not just dots.
- **Every star is enterable**: systems generate on approach (within ~1 ly) and
  tear down on departure (~1.8 ly, hysteresis), each unique to its star's seed.
- Procedural star system: star (emissive sphere + halo), planets on Kepler
  orbits with orbit lines, optional moons, gas giants vs. terrestrials,
  habitable-zone water worlds, distance markers for findability.
- **Planetary rings**: banded, two-sided, sun-lit annuli on some gas giants,
  with Cassini-like gaps, the planet's shadow cast across the rings, and a
  translucent backlit glow.
- **Diving into gas giants**: a gas giant has *no solid surface* — you fall
  through it. [`gasgiant.*`](src/universe/gasgiant.h) models the H₂/He envelope
  as a **dry adiabat** (`T(d)=T₀+Γd`, `Γ=g/cp`; `P=P₀(T/T₀)^3.5` from hydrostatic
  balance; ideal-gas density saturated toward ~1 g/cm³ where the real EOS
  stiffens). It reproduces a Jupiter analog to ~10–15 % (validated against the
  Galileo probe + literature by an independent multi-agent physics review): 1 bar
  /173 K at the ammonia clouds → ~180 bar/760 K at 300 km → **hotter than the
  Sun's surface by ~3000 km** → a **~1.4 Mbar / ~10 000 K liquid-metallic-hydrogen
  crush floor** that no hull survives. Instead of bouncing off the cloud tops
  (the old behaviour), the camera *sinks*: an ever-denser atmosphere applies a
  terminal-velocity **drag** (control speed ∝ 1/√ρ) so a fast plunge becomes a
  slow, doomed crawl, and the crush depth — not the clouds — is the collision
  floor ([`main.cpp`](src/main.cpp)). The HUD turns into descent telemetry (depth,
  pressure, temperature, wind, the current physical layer, and an escalating
  hull-failure warning), and [`gasdive_render`](src/render/gasdive_render.h) veils
  the screen in thickening, churning, lightning-lit murk that goes black as
  sunlight dies and then glows with the **blackbody colour of the heat around
  you**. Asserted headlessly in [`test_core.cpp`](tools/test_core.cpp).
- **Asteroid belts**: dense point fields orbiting in a system's ecliptic plane,
  placed in the widest planetary gap (+ an optional outer "Kuiper" belt), built
  on demand per system and rigidly drifting with sim time.
- **Interstellar nebulae**: faint, colored, fbm-textured additive gas clouds
  spread along the spiral arms, giving the galaxy glowing nebulosity.
- **Chunked-LOD planet terrain**: cube-face quadtree subdividing by camera
  distance, one shared grid mesh + skirts to hide cracks; surface keeps
  resolving as you descend. The height field composes warped continents, ridged
  mountain ranges, carved canyons/ravines and optional mesa terracing
  (`terrain()` in [`planet_render.cpp`](src/render/planet_render.cpp), mirrored
  on the CPU in [`system.cpp`](src/universe/system.cpp) `surfaceRadius` for
  collision). Displacement is **signed** about a datum, so basins, ocean floors
  and rift valleys are real geometry. Per-vertex terrain normals (central
  difference of the displaced surface) give relief shading and slope-based rock
  on cliffs; snow avoids sheer faces. **Close-up detail** comes from a robust
  32-bit integer-hash noise (`kDetailNoise`) that stays spatially coherent at
  planet-scale coordinates (the cheap float hash does not), sampled in stable
  planet-fixed metres for a distance-faded detail-normal bump plus multi-scale
  albedo texturing — so the ground gains rock/dune grain as you descend without
  the texture swimming as the camera moves.
- **Realistic water**: a sea-level surface walked through the *same* chunk-LOD
  quadtree as the terrain (a single fixed-tessellation sphere had ~100 km
  triangles up close, which broke vertex log-depth and vanished on rotation).
  It is shaded with multi-scale animated wave normals — stable planet-fixed
  swells plus fine camera-relative chop — that are **faded toward the smooth
  sphere normal with distance** so sub-pixel wave detail can't alias the
  specular into white-noise sparkle; a Schlick-Fresnel sky term, a soft
  tone-mapped sun reflection (moderate exponent for the same anti-alias reason),
  and depth-tinted shallows that let the sandy seabed show through near shore.
  Dry-land fragments are discarded for crisp coastlines, and fully-deep chunks
  skip the per-fragment terrain sample entirely (a per-chunk `u_coast` flag set
  from corner samples) to keep open ocean cheap. Lava worlds reuse it as an
  emissive molten sea. The sea surface also acts as a collision floor, so you
  skim oceans instead of dropping to the bare seabed.
- **Multi-galaxy universe**: a field of thousands of galaxies (the home spiral at
  the origin, the rest clustered cosmic-web-style across ~5e24 m / ~1 Gly) in five
  morphologies — spiral, barred spiral, elliptical, irregular, lenticular — each
  with its own seed-driven star distribution, colour population, diffuse glow and
  nebulosity. A **two-level generate-on-approach LOD** keeps memory bounded: every
  galaxy is one procedurally-drawn billboard
  ([galaxy_sprite_render](src/render/galaxy_sprite_render.h) — its fragment shader
  recovers disk-plane coordinates by inverting the screen-projected disk basis and
  paints the morphology at the galaxy's true inclination, with a beacon size-floor
  so distant galaxies stay visible and a detail-fade so small ones don't alias)
  until the camera nears one, at which point that single galaxy resolves into its
  full ~200k-star catalogue (and, deeper in, a star's planetary system) — torn
  down on departure with hysteresis (handoff at ~12× the galaxy radius, where it
  is small on screen), mirroring how star systems already activate. The active
  galaxy renders in its own **centered-local frame** so the camera-relative f32
  cast stays precise no matter where in the universe it sits; the centre offset is
  only ever applied in f64. The far plane is log-distributed out to 1e26 m.
- **Star-catalogue acceleration**: an adaptive [octree](src/universe/star_octree.h)
  built once over the (static) catalogue and reordered so each branch owns a
  contiguous index range. The per-frame nearest-star query is now an O(log N)
  descent instead of a full O(N) scan (~285× faster over the 200k-star field,
  bit-identical results), and the starfield frustum-culls whole branches via
  `glMultiDrawArrays` over the leaf-ordered vertex buffer (no per-frame upload),
  so cost tracks what's on screen — letting the field scale to far larger
  galaxies.
- 6DOF flight with distance-adaptive speed, time warp, telemetry HUD.

## Roadmap

Done: ✅ Chunked-LOD planet terrain · ✅ Multi-system galaxy (enterable stars) ·
✅ Surface-class world diversity (ocean/desert/ice/rock/lava, airless moons) ·
✅ Atmospheric scattering (Rayleigh/Mie single-scatter raymarch) ·
✅ Gas-giant rings · ✅ Asteroid belts · ✅ Interstellar nebulae ·
✅ Star-catalogue acceleration (octree: O(log N) nearest-star + frustum culling) ·
✅ Multi-galaxy universe (five morphologies, observable-universe scale, galaxy LOD) ·
✅ Scientifically-grounded gas-giant diving (adiabatic atmosphere, drag, crush depth).

Remaining:
1. **Fragment-stage log depth + per-fragment normals** — per-fragment depth for
   large triangles and derivative/analytic normals (terrain now has per-*vertex*
   finite-difference normals; moving them to the fragment stage would sharpen
   close-up lighting further).
2. **Scale-tier render passes** — explicit far/mid/near depth partitions for
   extreme dynamic range, plus HDR + bloom.
3. **Real text HUD** — bitmap-font overlay (target info, map) replacing the
   title-bar telemetry.
4. **Comets, binary stars** — more body/system variety (rings, asteroid belts,
   and nebulae are done).
5. **WebGPU/Vulkan backend** — abstract the GL layer behind a render interface.
