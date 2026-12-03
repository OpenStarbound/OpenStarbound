// OpenStarbound World-Space Shader Library
// Include in any fragment or vertex shader via:
//   #include "/rendering/lib/worldspace.glsl"

#ifndef OSB_WORLDSPACE_GLSL
#define OSB_WORLDSPACE_GLSL

const float PI = 3.14159265359;
const float TWO_PI = 6.28318530718;
const float GOLDEN_ANGLE = 2.39996322973;

// --- Built-in World-Space Uniforms (auto-bound by OpenGlRenderer) ---
uniform vec2 cameraWorldPosition;
uniform vec2 cameraWorldDelta;
uniform float cameraPixelRatio;
uniform float tilePixels;
uniform vec2 worldScreenMin;
uniform vec2 worldScreenSize;
uniform vec2 prevWorldScreenMin;
uniform vec2 prevWorldScreenSize;
uniform vec2 worldSize;
uniform float worldTime;
uniform float timeOfDay;
uniform float dayCycle;
uniform float dayLevel;
uniform float skyAlpha;
uniform bool inSpace;
uniform int frameIndex;
uniform float undergroundLevel;
uniform vec3 environmentLight;
uniform vec2 sunDirection;
uniform vec3 sunColor;
uniform vec2 sunScreenUv;
uniform float sunVisible;
uniform vec2 moonScreenUv;
uniform float moonVisible;
uniform vec2 tileGridOrigin;
uniform vec2 tileGridSize;
uniform vec2 tileGridOriginDelta;
uniform int lightCount;
uniform vec2 lightGridSize;
uniform bool fancyLightingEnabled;
uniform bool monochromeLighting;
uniform bool worldFullbright;
uniform int renderLayer;

// --- World-Space Data Textures ---
uniform sampler2D worldTileOptical;
uniform sampler2D worldTileAlbedo;
uniform sampler2D worldTileBackground;
uniform sampler2D worldTileEmission;
uniform sampler2D worldTileShape;
uniform sampler2D worldLights;
uniform sampler2D worldLightGrid;

// --- Coordinate Conversion Helpers ---

float wrapWorldDeltaX(float dx) {
  if (worldSize.x > 1.0) {
    float halfW = worldSize.x * 0.5;
    if (dx > halfW)
      dx -= worldSize.x;
    else if (dx < -halfW)
      dx += worldSize.x;
  }
  return dx;
}

vec2 worldToGridPos(vec2 worldPos) {
  vec2 d = worldPos - tileGridOrigin;
  d.x = wrapWorldDeltaX(d.x);
  return d;
}

vec2 gridPosToWorld(vec2 gridPos) {
  return tileGridOrigin + gridPos;
}

vec2 worldToGridUv(vec2 worldPos) {
  return worldToGridPos(worldPos) / max(tileGridSize, vec2(1.0));
}

vec2 screenUvToWorld(vec2 screenUv) {
  return worldScreenMin + screenUv * worldScreenSize;
}

vec2 worldToPrevScreenUv(vec2 worldPos) {
  vec2 d = worldPos - prevWorldScreenMin;
  d.x = wrapWorldDeltaX(d.x);
  return d / max(prevWorldScreenSize, vec2(0.0001));
}

bool isCellInGrid(ivec2 cell) {
  ivec2 gsize = ivec2(tileGridSize + vec2(0.5));
  return cell.x >= 0 && cell.y >= 0 && cell.x < gsize.x && cell.y < gsize.y;
}

ivec2 clampCellToGrid(ivec2 cell) {
  ivec2 maxCell = max(ivec2(0), ivec2(tileGridSize + vec2(0.5)) - ivec2(1));
  return clamp(cell, ivec2(0), maxCell);
}

// --- Tile Data Fetchers ---

vec4 fetchTileOptical(ivec2 cell) {
  return texelFetch(worldTileOptical, clampCellToGrid(cell), 0);
}

vec4 fetchTileAlbedo(ivec2 cell) {
  return texelFetch(worldTileAlbedo, clampCellToGrid(cell), 0);
}

vec4 fetchTileBackground(ivec2 cell) {
  return texelFetch(worldTileBackground, clampCellToGrid(cell), 0);
}

vec4 fetchTileEmission(ivec2 cell) {
  return texelFetch(worldTileEmission, clampCellToGrid(cell), 0);
}

vec4 fetchTileShape(ivec2 cell) {
  return texelFetch(worldTileShape, clampCellToGrid(cell), 0);
}

// Evaluate Starbound's 8-bit sloped block corner cut mask at local tile UV (fx, fy) in [0, 1]^2.
// Returns smooth anti-aliased coverage: 1.0 inside the triangular/chamfered block, 0.0 outside the diagonal cut.
float evalSlopeMaskCoverage(vec2 localUv, int mask) {
  if (mask == 0)
    return 1.0;

  float fx = localUv.x;
  float fy = localUv.y;
  float d = 1.0;

  // Full 45-degree diagonal cuts (slopeUL, slopeUR, slopeLL, slopeLR)
  if ((mask & 1) != 0)
    d = min(d, fx - fy);// UL cut -> keep LR triangle
  if ((mask & 2) != 0)
    d = min(d, 1.0 - fx - fy);// UR cut -> keep LL triangle
  if ((mask & 4) != 0)
    d = min(d, fx + fy - 1.0);// LL cut -> keep UR triangle
  if ((mask & 8) != 0)
    d = min(d, fy - fx);// LR cut -> keep UL triangle

  // Outer chamfered window/block corners (outerCornerUL/UR/LL/LR)
  if ((mask & 16) != 0)
    d = min(d, fx - fy + 0.44);// UL bevel
  if ((mask & 32) != 0)
    d = min(d, 1.44 - fx - fy);// UR bevel
  if ((mask & 64) != 0)
    d = min(d, fx + fy - 0.56);// LL bevel
  if ((mask & 128) != 0)
    d = min(d, fy - fx + 0.44);// LR bevel

  return smoothstep(-0.045, 0.045, d);
}

// Fetch background tile respecting sloped triangular/chamfered window & hull geometry!
vec4 fetchSlopedBackgroundAt(vec2 gridPos) {
  ivec2 cell = ivec2(floor(gridPos));
  vec4 bg = fetchTileBackground(cell);
  int bgMask = int(fetchTileShape(cell).g * 255.0 + 0.5);
  if (bgMask == 0)
    return bg;

  vec2 localUv = fract(gridPos);
  float cov = evalSlopeMaskCoverage(localUv, bgMask);
  if (cov >= 0.99)
    return bg;

  // Outside the sloped diagonal cut: blend cleanly with the adjacent background on the cut side
  // (e.g. solid hull wall outside a triangular sloped glass window, or open sky outside a sloped roof!)
  ivec2 offX = ivec2(localUv.x < 0.5 ? -1 : 1, 0);
  ivec2 offY = ivec2(0, localUv.y < 0.5 ? -1 : 1);
  vec4 outsideBg = 0.5 * (fetchTileBackground(cell + offX) + fetchTileBackground(cell + offY));
  return mix(outsideBg, bg, cov);
}

// Fetch foreground optical properties respecting sloped triangular/chamfered block geometry!
vec4 fetchSlopedOpticalAt(vec2 gridPos) {
  ivec2 cell = ivec2(floor(gridPos));
  vec4 opt = fetchTileOptical(cell);
  int fgMask = int(fetchTileShape(cell).r * 255.0 + 0.5);
  if (fgMask == 0 || opt.a <= 0.01)
    return opt;

  float cov = evalSlopeMaskCoverage(fract(gridPos), fgMask);
  return opt * cov;
}

// Circular 9-tap slope-aware background sample:
// Naturally rounds sharp 90-degree cutout corners behind octagonal/beveled windows
// AND follows exact 45-degree triangular edges on sloped glass/hull blocks!
vec4 sampleSmoothBackground(vec2 gridPos) {
  const float r = 0.44;
  const float rd = 0.31;
  vec4 b = fetchSlopedBackgroundAt(gridPos) * 0.24;
  b += fetchSlopedBackgroundAt(gridPos + vec2(-r, 0.0)) * 0.11;
  b += fetchSlopedBackgroundAt(gridPos + vec2(r, 0.0)) * 0.11;
  b += fetchSlopedBackgroundAt(gridPos + vec2(0.0, -r)) * 0.11;
  b += fetchSlopedBackgroundAt(gridPos + vec2(0.0, r)) * 0.11;
  b += fetchSlopedBackgroundAt(gridPos + vec2(-rd, -rd)) * 0.08;
  b += fetchSlopedBackgroundAt(gridPos + vec2(rd, -rd)) * 0.08;
  b += fetchSlopedBackgroundAt(gridPos + vec2(-rd, rd)) * 0.08;
  b += fetchSlopedBackgroundAt(gridPos + vec2(rd, rd)) * 0.08;
  return b;
}

// --- Dynamic Light Struct & Fetcher ---

struct WorldLight {
  vec2 gridPos;
  float radius;
  float flags;// 0=Spread, 1=Point, 2=PointAsSpread, 3=Particle
  vec3 color;
  float intensity;
  vec2 beamDir;
  float pointBeam;
  float beamAmbience;
  float emitterRadius;
  vec2 areaHalf;// Half-extents of coalesced same-color area light (0 for single lights)
};

WorldLight fetchWorldLight(int idx) {
  vec4 r0 = texelFetch(worldLights, ivec2(0, idx), 0);
  vec4 r1 = texelFetch(worldLights, ivec2(1, idx), 0);
  vec4 r2 = texelFetch(worldLights, ivec2(2, idx), 0);
  vec4 r3 = texelFetch(worldLights, ivec2(3, idx), 0);
  WorldLight l;
  l.gridPos = r0.xy;
  l.radius = r0.z;
  l.flags = r0.w;
  l.color = r1.rgb;
  l.intensity = r1.w;
  l.beamDir = r2.xy;
  l.pointBeam = r2.z;
  l.beamAmbience = r2.w;
  l.emitterRadius = max(r3.x, 0.05);
  l.areaHalf = max(r3.zw, vec2(0.0));
  return l;
}

// Resolve closest emission point and linear center-to-edge weight across a merged area-light group
void resolveAreaLightTarget(WorldLight l, vec2 gridPos, out vec2 targetPos, out float areaEdgeWeight) {
  if (l.areaHalf.x <= 0.001 && l.areaHalf.y <= 0.001) {
    targetPos = l.gridPos;
    areaEdgeWeight = 1.0;
    return;
  }
  targetPos = clamp(gridPos, l.gridPos - l.areaHalf, l.gridPos + l.areaHalf);
  vec2 normOff = abs(targetPos - l.gridPos) / max(l.areaHalf, vec2(0.001));
  float edgeFrac = clamp(max(normOff.x, normOff.y), 0.0, 1.0);
  areaEdgeWeight = mix(1.0, 0.88, edgeFrac);
}

void decodeClusterSlot(float rawVal, vec2 local, out int idx, out float fade) {
  if (rawVal < -0.5) {
    idx = -1;
    fade = 0.0;
    return;
  }
  int slotBits = int(floor(rawVal + 0.5));
  idx = slotBits & 255;
  int miss = (slotBits >> 8) & 255;
  float f = 1.0;
  if (miss != 0) {
    if ((miss & 1) != 0) f *= smoothstep(0.0, 0.35, local.x);
    if ((miss & 2) != 0) f *= smoothstep(1.0, 0.65, local.x);
    if ((miss & 4) != 0) f *= smoothstep(0.0, 0.35, local.y);
    if ((miss & 8) != 0) f *= smoothstep(1.0, 0.65, local.y);
    if ((miss & 16)  != 0 && (miss & 5)  == 0) f *= 1.0 - smoothstep(0.35, 0.0, local.x) * smoothstep(0.35, 0.0, local.y);
    if ((miss & 32)  != 0 && (miss & 6)  == 0) f *= 1.0 - smoothstep(0.65, 1.0, local.x) * smoothstep(0.35, 0.0, local.y);
    if ((miss & 64)  != 0 && (miss & 9)  == 0) f *= 1.0 - smoothstep(0.35, 0.0, local.x) * smoothstep(0.65, 1.0, local.y);
    if ((miss & 128) != 0 && (miss & 10) == 0) f *= 1.0 - smoothstep(0.65, 1.0, local.x) * smoothstep(0.65, 1.0, local.y);
  }
  fade = f;
}

// Fetch the top 16 light indices & seamless border-fade weights for the 4x4 tile cluster containing gridPos
void fetchClusterLights(vec2 gridPos, out int indices[16], out float fades[16]) {
  ivec2 gSize = max(ivec2(1), ivec2(lightGridSize + vec2(0.5)));
  vec2 scaled = gridPos * 0.25;
  ivec2 c = clamp(ivec2(floor(scaled)), ivec2(0), gSize - ivec2(1));
  vec2 local = clamp(scaled - vec2(c), vec2(0.0), vec2(1.0));
  vec4 t0 = texelFetch(worldLightGrid, ivec2(c.x * 4, c.y), 0);
  vec4 t1 = texelFetch(worldLightGrid, ivec2(c.x * 4 + 1, c.y), 0);
  vec4 t2 = texelFetch(worldLightGrid, ivec2(c.x * 4 + 2, c.y), 0);
  vec4 t3 = texelFetch(worldLightGrid, ivec2(c.x * 4 + 3, c.y), 0);
  decodeClusterSlot(t0.x, local, indices[0], fades[0]);
  decodeClusterSlot(t0.y, local, indices[1], fades[1]);
  decodeClusterSlot(t0.z, local, indices[2], fades[2]);
  decodeClusterSlot(t0.w, local, indices[3], fades[3]);
  decodeClusterSlot(t1.x, local, indices[4], fades[4]);
  decodeClusterSlot(t1.y, local, indices[5], fades[5]);
  decodeClusterSlot(t1.z, local, indices[6], fades[6]);
  decodeClusterSlot(t1.w, local, indices[7], fades[7]);
  decodeClusterSlot(t2.x, local, indices[8], fades[8]);
  decodeClusterSlot(t2.y, local, indices[9], fades[9]);
  decodeClusterSlot(t2.z, local, indices[10], fades[10]);
  decodeClusterSlot(t2.w, local, indices[11], fades[11]);
  decodeClusterSlot(t3.x, local, indices[12], fades[12]);
  decodeClusterSlot(t3.y, local, indices[13], fades[13]);
  decodeClusterSlot(t3.z, local, indices[14], fades[14]);
  decodeClusterSlot(t3.w, local, indices[15], fades[15]);
}

// Fast 2-fetch loader for the top 5 Hero lights per 4x4 cluster (used by 1/3-res pt_trace;
// secondary fill lights in slots 5..15 are evaluated cheaply at tile-grid res into ptDirectFill MRT!)
void fetchClusterHeroLights(vec2 gridPos, out int indices[5], out float fades[5], out ivec2 clusterCoord) {
  ivec2 gSize = max(ivec2(1), ivec2(lightGridSize + vec2(0.5)));
  vec2 scaled = gridPos * 0.25;
  ivec2 c = clamp(ivec2(floor(scaled)), ivec2(0), gSize - ivec2(1));
  clusterCoord = c;
  vec2 local = clamp(scaled - vec2(c), vec2(0.0), vec2(1.0));
  vec4 t0 = texelFetch(worldLightGrid, ivec2(c.x * 4,     c.y), 0);
  vec4 t1 = texelFetch(worldLightGrid, ivec2(c.x * 4 + 1, c.y), 0);
  decodeClusterSlot(t0.x, local, indices[0], fades[0]);
  decodeClusterSlot(t0.y, local, indices[1], fades[1]);
  decodeClusterSlot(t0.z, local, indices[2], fades[2]);
  decodeClusterSlot(t0.w, local, indices[3], fades[3]);
  decodeClusterSlot(t1.x, local, indices[4], fades[4]);
}

// --- Noise, Hash & Color Space Utilities ---

float luminance(vec3 c) {
  return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

float interleavedGradientNoise(vec2 pixelPos, int frame) {
  vec2 p = pixelPos + float(frame & 255) * vec2(5.588238, 5.588238);
  return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

vec2 hash22(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.xx + p3.yz) * p3.zy);
}

vec3 rgbToYCoCg(vec3 rgb) {
  float co = rgb.r - rgb.b;
  float t = rgb.b + co * 0.5;
  float cg = rgb.g - t;
  float y = t + cg * 0.5;
  return vec3(y, co, cg);
}

vec3 yCoCgToRgb(vec3 ycocg) {
  float t = ycocg.x - ycocg.z * 0.5;
  float g = ycocg.z + t;
  float b = t - ycocg.y * 0.5;
  float r = b + ycocg.y;
  return vec3(r, g, b);
}

// --- Wavelength-Dependent Optical Absorption Shaping ---

vec3 shapeSpectralAbsorption(vec3 sigma, float opticalClass, float dispersionAmount, float penetrationScale) {
  vec3 s = sigma / max(penetrationScale, 0.25);
  if (opticalClass <= 0.01)
    return s;

  float meanS = (s.r + s.g + s.b) / 3.0;
  vec3 chromaDiff = s - vec3(meanS);

  if (opticalClass >= 0.70) {
    vec3 wavelengthBias = vec3(-0.22, 0.0, 0.28) * meanS * dispersionAmount;
    s = max(vec3(0.08), vec3(meanS) + chromaDiff * (0.65 + 0.55 * dispersionAmount) + wavelengthBias);
  } else {
    s = max(vec3(0.01), vec3(meanS) + chromaDiff * (0.75 + 0.65 * dispersionAmount));
  }
  return s;
}

vec2 estimateSurfaceNormal(ivec2 cell) {
  float oL = fetchTileOptical(cell + ivec2(-1, 0)).a;
  float oR = fetchTileOptical(cell + ivec2(1, 0)).a;
  float oD = fetchTileOptical(cell + ivec2(0, -1)).a;
  float oU = fetchTileOptical(cell + ivec2(0, 1)).a;
  vec2 grad = vec2(oL - oR, oD - oU);
  float len = length(grad);
  return len > 0.01 ? (grad / len) : vec2(0.0, 1.0);
}

// --- Exact 2D Amanatides & Woo DDA Spectral Raymarcher (with Sloped Triangle Clipping!) ---

vec3 traceSpectralTransmittance(
  vec2 startGridPos,
  vec2 endGridPos,
  float dispersionAmount,
  float penetrationScale,
  int maxSteps) {
  vec2 delta = endGridPos - startGridPos;
  float totalDist = length(delta);
  if (totalDist < 0.001)
    return vec3(1.0);

  vec2 dir = delta / totalDist;
  ivec2 cell = ivec2(floor(startGridPos));
  ivec2 endCell = ivec2(floor(endGridPos));

  ivec2 stepDir = ivec2(dir.x >= 0.0 ? 1 : -1, dir.y >= 0.0 ? 1 : -1);
  vec2 invDir = vec2(
    abs(dir.x) > 1e-6 ? (1.0 / abs(dir.x)) : 1e6,
    abs(dir.y) > 1e-6 ? (1.0 / abs(dir.y)) : 1e6);

  vec2 nextBoundary = vec2(
    dir.x >= 0.0 ? (float(cell.x + 1) - startGridPos.x) : (startGridPos.x - float(cell.x)),
    dir.y >= 0.0 ? (float(cell.y + 1) - startGridPos.y) : (startGridPos.y - float(cell.y)));
  vec2 tMax = nextBoundary * invDir;

  vec3 opticalDepth = vec3(0.0);
  float t = 0.0;
  int stepLimit = min(maxSteps, int(totalDist * 1.45) + 4);

  for (int i = 0; i < stepLimit; ++i) {
    float tNext = min(min(tMax.x, tMax.y), totalDist);
    float segLen = max(tNext - t, 0.0);

    vec4 opt = fetchTileOptical(cell);
    float optClass = opt.a;
    if (optClass > 0.01) {
      float slopeCov = 1.0;
      int fgMask = int(fetchTileShape(cell).r * 255.0 + 0.5);
      if (fgMask != 0) {
        vec2 midPos = startGridPos + dir * (t + segLen * 0.5);
        slopeCov = evalSlopeMaskCoverage(fract(midPos), fgMask);
      }

      if (slopeCov > 0.02) {
        vec3 sigma = shapeSpectralAbsorption(opt.rgb, optClass, dispersionAmount, penetrationScale);
        float entryScale = 1.0;
        if (i == 0) {
          entryScale = (optClass >= 0.70) ? (0.14 + 0.36 * clamp(segLen, 0.0, 1.0)) : 0.42;
        } else if (cell == endCell) {
          entryScale = (optClass >= 0.70) ? 0.28 : 0.52;
        }
        opticalDepth += sigma * (segLen * entryScale * slopeCov);

        if (min(opticalDepth.r, min(opticalDepth.g, opticalDepth.b)) > 5.8)
          return vec3(0.0);
      }
    } else {
      opticalDepth += vec3(0.008, 0.009, 0.010) * segLen;
    }

    if (tNext >= totalDist - 1e-4)
      break;

    t = tNext;
    if (tMax.x < tMax.y) {
      tMax.x += invDir.x;
      cell.x += stepDir.x;
    } else {
      tMax.y += invDir.y;
      cell.y += stepDir.y;
    }
  }

  return exp(-opticalDepth);
}

// Balanced light attenuation & intensity weight by Starbound light type
float computeLightAttenuation(WorldLight l, vec2 toLight, float dist, float distSq) {
  float normDist = dist / l.radius;
  float falloff;
  float typeWeight;

  if (l.flags > 2.5) {
    falloff = pow(max(1.0 - normDist, 0.0), 1.65) / (1.0 + distSq * 0.014);
    typeWeight = 0.56;
  } else if (l.flags > 0.5 && l.flags < 1.5) {
    falloff = pow(max(1.0 - normDist, 0.0), 1.28) / (1.0 + distSq * 0.0022);
    typeWeight = 1.38;
  } else {
    falloff = pow(max(1.0 - normDist, 0.0), 1.22) / (1.0 + distSq * 0.0026);
    typeWeight = 1.92;
  }

  if (l.flags > 0.5 && l.flags < 1.5 && l.pointBeam > 0.001 && dist > 0.001) {
    vec2 dirFromLight = -toLight / dist;
    float cone = clamp(1.0 - l.pointBeam * (1.0 - dot(dirFromLight, l.beamDir)), 0.0, 1.0);
    cone = cone * cone * (3.0 - 2.0 * cone);
    falloff *= mix(clamp(l.beamAmbience, 0.0, 1.0), 1.0, cone);
  }

  return falloff * typeWeight;
}

// Smooth local sky + angled diffused sunbeam (with sloped triangular window geometry!)
vec3 evaluateSkyContribution(
  vec2 gridPos,
  vec2 rayDir,
  float dispersionAmount,
  float penetrationScale,
  int maxSkySteps) {
  float worldY = tileGridOrigin.y + gridPos.y;
  float aboveGround = smoothstep(undergroundLevel - 5.0, undergroundLevel + 2.0, worldY);
  if (aboveGround <= 0.001)
    return vec3(0.0);

  vec3 envLum = environmentLight + sunColor;
  if (max(envLum.r, max(envLum.g, envLum.b)) <= 0.002)
    return vec3(0.0);

  ivec2 startCell = ivec2(floor(gridPos));
  vec4 startOpt = fetchSlopedOpticalAt(gridPos);

  // 1) Smooth, slope-aware local ambient sky fill (rounded on beveled windows, triangular on sloped glass!)
  vec4 smoothBg = sampleSmoothBackground(gridPos);
  vec3 localSky = vec3(0.0);
  // Smoothstep trims faint outer corner bleed so square cutout corners don't protrude past octagonal frames
  float bgOpen = smoothstep(0.14, 0.88, clamp(1.0 - smoothBg.a, 0.0, 1.0));
  if (bgOpen > 0.01) {
    vec3 bgTint = mix(max(smoothBg.rgb, vec3(0.22)), vec3(1.0), smoothstep(0.15, 0.85, bgOpen));
    vec3 fgAtten = vec3(1.0);
    if (startOpt.a > 0.01) {
      vec3 s = shapeSpectralAbsorption(startOpt.rgb, startOpt.a, dispersionAmount, penetrationScale);
      fgAtten = exp(-s * ((startOpt.a >= 0.70) ? 0.25 : 0.40));
    }
    localSky = environmentLight * bgTint * fgAtten * (bgOpen * 0.34);
  }

  // 2) Angled, diffused directional sunlight/moonlight ray
  vec2 dir = normalize(rayDir);
  ivec2 cell = startCell;
  ivec2 stepDir = ivec2(dir.x >= 0.0 ? 1 : -1, dir.y >= 0.0 ? 1 : -1);
  vec2 invDir = vec2(
    abs(dir.x) > 1e-6 ? (1.0 / abs(dir.x)) : 1e6,
    abs(dir.y) > 1e-6 ? (1.0 / abs(dir.y)) : 1e6);
  vec2 nextBoundary = vec2(
    dir.x >= 0.0 ? (float(cell.x + 1) - gridPos.x) : (gridPos.x - float(cell.x)),
    dir.y >= 0.0 ? (float(cell.y + 1) - gridPos.y) : (gridPos.y - float(cell.y)));
  vec2 tMax = nextBoundary * invDir;

  vec3 opticalDepth = vec3(0.0);
  float solidAccum = 0.0;
  float t = 0.0;
  vec3 sunHit = vec3(0.0);

  for (int i = 0; i < maxSkySteps; ++i) {
    float tNext = min(tMax.x, tMax.y);
    float segLen = max(tNext - t, 0.0);

    if (!isCellInGrid(cell)) {
      if (tileGridOrigin.y + float(cell.y) > undergroundLevel && solidAccum < 1.2)
        sunHit = sunColor * exp(-opticalDepth) * 0.58;
      break;
    }

    vec2 midPos = gridPos + dir * (t + segLen * 0.5);
    vec4 opt = fetchSlopedOpticalAt(midPos);
    vec4 bg = fetchSlopedBackgroundAt(midPos);
    float cellWorldY = tileGridOrigin.y + float(cell.y);

    if (cellWorldY > undergroundLevel && bg.a < 0.92 && opt.a < 0.70) {
      bool isDiffusingWindow = bg.a > 0.08;
      vec3 bgTint = isDiffusingWindow
        ? mix(vec3(1.0), max(bg.rgb, vec3(0.22)), 0.72) * 0.42
        : vec3(0.62);
      float shaftFalloff = exp(-t * (isDiffusingWindow ? 0.095 : 0.055));
      sunHit = sunColor * bgTint * exp(-opticalDepth) * shaftFalloff;
      break;
    }

    if (opt.a > 0.01) {
      vec3 sigma = shapeSpectralAbsorption(opt.rgb, opt.a, dispersionAmount, penetrationScale);
      float entryScale = (i == 0) ? ((opt.a >= 0.70) ? 0.24 : 0.40) : 1.0;
      if (opt.a >= 0.70) {
        solidAccum += segLen * entryScale;
        opticalDepth += sigma * (segLen * entryScale * 1.45);
        if (solidAccum > 1.6)
          break;
      } else {
        opticalDepth += sigma * (segLen * entryScale);
      }
      if (min(opticalDepth.r, min(opticalDepth.g, opticalDepth.b)) > 5.0)
        break;
    } else {
      opticalDepth += vec3(0.016, 0.018, 0.020) * segLen;
    }

    t = tNext;
    if (tMax.x < tMax.y) {
      tMax.x += invDir.x;
      cell.x += stepDir.x;
    } else {
      tMax.y += invDir.y;
      cell.y += stepDir.y;
    }
  }

  return (localSky + sunHit) * aboveGround;
}

#endif// OSB_WORLDSPACE_GLSL
