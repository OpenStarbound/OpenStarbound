# World-Space Shader Engine

OpenStarbound's rebuilt shader engine extends the renderer beyond screen-space post-processing with **first-class world-space shading**, **multi-stage render hooks**, **GPU world tile & light buffers**, **custom framebuffer formats/sizing/MRT**, **GLSL `#include` preprocessing**, and a **default Path-Traced Spectral GI lighting pipeline**.

All existing screen-space post-process shader mods remain 100% backwards-compatible.

---

## 1. Pipeline Stages (`stage`)

Every entry in `/client.config:postProcessLayers` can declare an optional `"stage"` field (default: `"postWorld"`):

| Stage | Execution Point | Typical Use Cases |
|---|---|---|
| `"lighting"` | After world tile/light GPU buffers upload, before world geometry renders | Custom path-traced GI, shadow maps, volumetric light fields |
| `"preWorld"` | After sky, stars, horizon, and orbiters; before parallax & tiles | Sky atmosphere, sunsets, custom celestial/cloud shaders |
| `"postParallax"` | After distant parallax layers; before background props & background tiles | Distant parallax depth-of-field blur, aerial perspective haze |
| `"postBackground"` | After background tiles; before midground, entities, and liquids | Cave depth haze, background wall atmospheric fog |
| `"postLiquid"` | After liquids; before foreground tiles | Water reflections, ripples, underwater caustics, refraction |
| `"postForeground"` | After foreground tiles, entities, and front particles; before nametags/bars | Volumetric god-rays, world-space distortion, weather collisions |
| `"postWorld"` | After all world rendering; before UI (default) | HDR bloom, tone-mapping, CRT, color grading, screen effects |

In-world stages automatically restore the `"world"` shader and `"main"` framebuffer after executing.

---

## 2. Built-in World-Space Uniforms

Any shader (vertex or fragment) that declares any of the uniforms below receives them automatically every frame without listing them in `effectParameters`:

```glsl
uniform vec2 screenSize;            // Active render target size in pixels
uniform vec2 renderTargetSize;      // Same as active FBO size
uniform vec2 fullScreenSize;        // Full window size in pixels

uniform vec2 cameraWorldPosition;   // Camera center in world tile coordinates
uniform vec2 cameraWorldDelta;      // Wrapped camera displacement since previous frame
uniform float cameraPixelRatio;     // Current zoom level
uniform float tilePixels;           // Always 8.0

uniform vec2 worldScreenMin;        // Bottom-left viewport corner in world tiles
uniform vec2 worldScreenSize;       // Viewport width/height in world tiles
uniform vec2 prevWorldScreenMin;    // Previous frame bottom-left (unwrapped relative to current frame)
uniform vec2 prevWorldScreenSize;   // Previous frame viewport size in world tiles
uniform vec2 worldSize;             // World dimensions in tiles (X wraps horizontally)

uniform float worldTime;            // Continuous world time in seconds
uniform float timeOfDay;            // Normalized time of day [0, 1)
uniform float dayCycle;             // Sky cycle phase: 0=dawn, 1=noon, 2=dusk, 3=midnight
uniform float dayLevel;             // Daylight factor [0=midnight, 1=midday]
uniform float skyAlpha;             // Atmospheric sky opacity [0, 1]
uniform bool inSpace;               // True in orbit, warp, or atmosphereless worlds
uniform int frameIndex;             // Monotonically increasing frame counter
uniform float undergroundLevel;     // Surface/underground Y boundary in tiles
uniform vec3 environmentLight;      // Current sky ambient light RGB
uniform vec2 sunDirection;          // Normalized 2D vector pointing toward sun/moon
uniform vec3 sunColor;              // Directional sun/moon light color
uniform vec2 sunScreenUv;           // Exact screen-space UV of Starbound's rendered Sun orbiter
uniform float sunVisible;           // Smooth visibility of the Sun above/near horizon [0, 1]
uniform vec2 moonScreenUv;          // Exact screen-space UV of the primary visible Moon orbiter
uniform float moonVisible;          // 1.0 when a Moon orbiter is visible on screen, else 0.0

uniform vec2 tileGridOrigin;        // World tile coordinate of texel (0,0) in tile buffers
uniform vec2 tileGridSize;          // Size in tiles of the GPU tile buffers (viewport + 32-tile border)
uniform vec2 tileGridOriginDelta;   // Integer tile shift of tileGridOrigin since previous frame
uniform vec2 lightGridSize;         // Cluster grid dimensions (ceil(tileGridSize / 4)) for worldLightGrid
uniform int lightCount;             // Active lights uploaded to worldLights (0..128)

uniform bool fancyLightingEnabled;  // True when path-traced lighting is active
uniform bool hasTilePreview;        // True when Matter Manipulator / Paint Tool / placement tile previews are active
uniform bool monochromeLighting;    // True when monochrome lighting is enabled
uniform bool worldFullbright;       // True when world fullbright is enabled
uniform int renderLayer;            // Current world render layer ID
uniform int tileRenderLayer;        // 0 = non-tile/entities, 1 = background tiles, 2 = foreground/midground tiles
```

Fullscreen effects using `basic.vert` also automatically receive:
```glsl
in vec2 fragmentUv;            // Normalized [0, 1] viewport UV
in vec2 fragmentWorldPosition; // Continuous world position in tile coordinates
```
And `world.vert` passes both `fragmentScreenUv` and `fragmentWorldPosition` into `world.frag`.

---

## 3. GPU World-Space Data Textures

Declared in `/rendering/opengl.config` and updated every frame:

- **`worldTileOptical`** (`RGBA32F`, `tileGridSize`):
  - `RGB`: Per-wavelength Beer-Lambert absorption `sigma = (sigmaR, sigmaG, sigmaB)` per tile.
  - `A`: Optical class:
    - `0.0` = empty air
    - `(0.0, 0.25]` = liquid (water, poison, lava, slime liquid, etc.)
    - `(0.25, 0.70]` = translucent/semi-transparent solid (glass, stained glass, slime, jelly, ice, crystal, windows, bars)
    - `[0.70, 1.0]` = opaque solid block
- **`worldTileAlbedo`** (`RGBA8`, `tileGridSize`):
  - `RGB`: Foreground tile (or liquid) surface albedo, including biome `hueShift` and paint tool `colorVariant`.
  - `A`: Surface bounce reflectivity / scatter factor `[0, 1]`.
- **`worldTileBackground`** (`RGBA8`, `tileGridSize`):
  - `RGB`: Background wall albedo (hue-shifted & painted).
  - `A`: Background wall opacity (`0.0` = open sky, `0.35` = tinted glass window, `1.0` = solid wall).
- **`worldTileEmission`** (`RGBA32F`, `tileGridSize`):
  - `RGB`: Tile & liquid radiant light emission.
  - `A`: Liquid fill level `[0, 1]`.
- **`worldTileShape`** (`RGBA8`, `tileGridSize`):
  - `R`: Foreground 8-bit sloped corner cut bitmask (`slopeUL/UR/LL/LR` + `outerCornerUL/UR/LL/LR`).
  - `G`: Background 8-bit sloped corner cut bitmask.
  - `B`: Per-tile surface specularity `[0, 1]` (used by per-pixel normal relief & specular shading).
  - `A`: 8-bit 4-way same-material tile connectivity bitmask (bits 0..3 = foreground L/R/D/U, bits 4..7 = background L/R/D/U; used for seamless connected-tile normal mapping).
- **`worldTilePreview`** (`RGBA8`, `tileGridSize`, linear-filtered, uploaded only when `hasTilePreview == true`):
  - `RGB`: Tool preview highlight tint color (Matter Manipulator, Paint Tool, background block placement).
  - `A`: `1.0` on highlighted preview tiles, `0.0` elsewhere.
- **`worldLights`** (`RGBA32F`, `4 x max(1, lightCount)`):
  - `texelFetch(worldLights, ivec2(0, i), 0)`: `(gridPos.x, gridPos.y, radius, flags)` (`0=Spread, 1=Point, 2=PointAsSpread, 3=Particle`)
  - `texelFetch(worldLights, ivec2(1, i), 0)`: `(color.r, color.g, color.b, maxIntensity)`
  - `texelFetch(worldLights, ivec2(2, i), 0)`: `(beamDir.x, beamDir.y, pointBeam, beamAmbience)`
  - `texelFetch(worldLights, ivec2(3, i), 0)`: `(emitterRadius, falloffPower, areaHalf.x, areaHalf.y)` (`areaHalf > 0` indicates a coalesced extended area emitter box centered at `gridPos`)
- **`worldLightGrid`** (`RGBA32F`, `(lightGridSize.x * 4) x lightGridSize.y`):
  - 4×4-tile spatial acceleration grid storing up to 16 dominant `worldLights` indices per cluster (`-1.0` sentinel for empty slots); bits `0..7` store the light index and bits `8..15` store an 8-neighbor open-air eviction mask (L, R, D, U, LL, LR, UL, UR) for seamless cluster-border fade-out:
  - `texelFetch(worldLightGrid, ivec2(cx * 4 + 0..3, cy), 0)`: packed light slots `0..15`

---

## 4. GLSL `#include`, `#define`, Blend Modes, and Framebuffer Options

### `#include` and `defines`
Any shader loaded by `loadEffectConfig` supports recursive `#include "/path/to/file.glsl"` (or relative paths) and an optional `"defines"` object in the effect `.config`:
```glsl
#version 140
#include "/rendering/lib/worldspace.glsl"
```
```json
{
  "blendMode" : "replace",
  "defines" : { "MY_MODE" : 2, "USE_CAUSTICS" : true }
}
```
Supported `"blendMode"` values: `"alpha"` (default), `"additive"`, `"additiveRaw"`, `"multiply"`, `"replace"`.

### Framebuffer Options (`/rendering/opengl.config`)
```json
"myWorldBuffer" : {
  "sizeMode" : "tileGrid",        // "screen" (default), "fixed", or "tileGrid"
  "sizeDiv" : 2,                  // used when sizeMode == "screen"
  "sizeMul" : 1,                  // used when sizeMode == "tileGrid"
  "format" : "RGBA16F",           // RGB8, RGBA8, R16F, RG16F, RGB16F, RGBA16F, R32F, RG32F, RGB32F, RGBA32F
  "double" : true,                // ping-pong double-buffering for temporal / multi-pass effects
  "clear" : false,                // preserve previous frame contents across frames
  "allowMultisample" : false,     // keep as sampler2D even when Super-Sampled AA is enabled
  "attachments" : [               // optional Multiple Render Targets (MRT)
    { "format" : "RGBA16F" },
    { "format" : "RG16F" }
  ]
}
```
When an effect samples an MSAA framebuffer (like `"main"`) via `frameBufferTextures`, the renderer automatically resolves MSAA to a `sampler2D` texture.

---

## 5. Custom Optical Material Properties for Mods

Mods can customize how light penetrates, tints, and bounces off any block or liquid by:
1. Patching `/rendering/optical_materials.config` (`classes`, `materials`, `liquids`), **or**
2. Embedding `"opticalProperties"` directly inside any `.material` or `.liquid` asset:

```json
"opticalProperties" : {
  "absorption" : [0.75, 0.18, 0.88],
  "albedo" : [0.35, 0.90, 0.42],
  "opticalClass" : 0.48,
  "reflectivity" : 0.72,
  "specularity" : 0.65,
  "chromaticTransmission" : true
}
```

---

## 6. Built-in Path-Traced Spectral GI Pipeline

Controlled by `"pathTracedLighting"` (default `true`, synced with **Graphics → PATH-TRACED LIGHT** and **Shaders → Path-Traced GI**), coexisting cleanly alongside OpenStarbound's `"NEW LIGHTING"` (`"newLighting"`, default `false`) and vanilla classic lighting (both disabled):
1. **`lighting` stage**: `pt_direct` (tile-grid infinite-bounce GI cache) → `pt_trace` (1/3-res Beer-Lambert spectral path tracer with window diffusion & sloped geometry) → `pt_temporal` (world-space reprojection & YCoCg variance clamp) → `pt_denoise` (edge-preserving cross-bilateral filter).
2. **`preWorld` stage**: `sky_atmo` (Rayleigh/Mie sunset & sunrise scattering, daytime HDR sky glow, and Moon halo locked onto Starbound's real orbiters).
3. **`postParallax` stage**: `bg_depth` (depth-of-field blur strictly on distant parallax & sky layers, keeping background props & wall tiles pixel-crisp).
4. **`world` shader**: Bicubic `ptLightMap` sampling + per-pixel normal-map relief & material-aware specular highlights.
5. **`postWorld` stage**: `pt_shafts` (1/3-res hybrid world-space window/cave/Snell-refracted underwater shafts + sky-gated solar crepuscular god rays) → `pt_post` (gentle peripheral edge blur, dual-ring HDR bloom, full-res masked light-shaft compositing, and soft filmic tone-mapping).

