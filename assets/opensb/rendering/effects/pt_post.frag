#version 140

#include "/rendering/lib/worldspace.glsl"

uniform sampler2D sceneTexture;
uniform vec2 sceneTextureSize;
uniform sampler2D ptShaftsTex;
uniform vec2 ptShaftsTexSize;
uniform sampler2D ptLightMap;

uniform float ptBloomIntensity;
uniform float ptBloomThreshold;
uniform float ptEdgeBlur;
uniform float ptLightShafts;
uniform float ptHighlightCap;

in vec2 fragmentUv;
in vec2 fragmentWorldPosition;

out vec4 outColor;

// Fast 2D Voronoi ridge caustic web (bright sparkling filaments where cell boundaries meet!)
float causticRidge(vec2 p, float t) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  float d1 = 2.0;
  float d2 = 2.0;
  for (int y = -1; y <= 1; ++y) {
    for (int x = -1; x <= 1; ++x) {
      vec2 nb = vec2(float(x), float(y));
      vec2 cell = mod(i + nb, 256.0);
      vec2 h = hash22(cell);
      vec2 pt = nb + 0.5 + 0.42 * sin(t + TWO_PI * h) - f;
      float d = length(pt);
      if (d < d1) {
        d2 = d1;
        d1 = d;
      } else if (d < d2) {
        d2 = d;
      }
    }
  }
  float ridge = clamp(1.0 - (d2 - d1) * 3.2, 0.0, 1.0);
  return pow(ridge, 2.3);
}

vec3 extractBright(vec3 color, float threshold) {
  float lum = max(color.r, max(color.g, color.b));
  float soft = clamp((lum - threshold + 0.22) / 0.46, 0.0, 1.0);
  float contrib = max(lum - threshold, 0.0) + soft * soft * 0.10;
  // Smoothly cap extreme bloom spikes so bright lights stay dreamy, not blinding
  contrib = contrib / (1.0 + contrib * 0.85);
  return color * (contrib / max(lum, 1e-4));
}

// Configurable smooth per-channel Reinhard highlight roll-off (ptHighlightCap in [0.50 .. 1.50]):
// Keeps midtones 100% faithful while smoothly taming blown-out whites & skies with user-tunable ceiling.
vec3 softFilmicToneMap(vec3 color) {
  float cap = clamp(ptHighlightCap, 0.45, 1.60);
  float t = clamp((cap - 0.50) / 1.00, 0.0, 1.0);
  float shoulderStart = mix(0.60, 0.88, t);
  float peakWhite = mix(0.93, 1.00, t);
  float head = max(peakWhite - shoulderStart, 0.05);
  float k = mix(0.50, 1.05, t);
  vec3 base = min(color, vec3(shoulderStart));
  vec3 over = max(color - vec3(shoulderStart), vec3(0.0));
  vec3 scaledOver = over * k;
  vec3 compressed = (head * scaledOver) / (vec3(head) + scaledOver);
  return base + compressed;
}

void main() {
  vec2 texel = 1.0 / max(sceneTextureSize, vec2(1.0));
  vec2 baseUv = fragmentUv;
  vec4 scene = texture(sceneTexture, baseUv);
  vec3 color = scene.rgb;

  vec2 gridPos = worldToGridPos(fragmentWorldPosition);
  ivec2 cell = ivec2(floor(gridPos));
  float fgSolid = fetchSlopedOpticalAt(gridPos).a > 0.72 ? 1.0 : 0.0;

  // 0) Underwater Refraction Distortion + Organic 2-Layer Voronoi Web Caustics
  //    Everything inside/behind water gets subtle rippling wave refraction + sparkling light caustics!
  if (fancyLightingEnabled && !worldFullbright) {
    float cellLiq = fetchTileEmission(cell).a;
    float cellAboveLiq = fetchTileEmission(cell + ivec2(0, 1)).a;
    float subY = fract(gridPos.y);
    float waterMask = (cellAboveLiq > 0.08)
        ? smoothstep(0.05, 0.25, cellLiq)
        : smoothstep(0.05, 0.20, cellLiq) * (1.0 - smoothstep(cellLiq - 0.07, cellLiq + 0.02, subY));

    if (waterMask > 0.01) {
      vec2 wPos = fragmentWorldPosition;
      float wx = sin(wPos.y * 2.5 + worldTime * 2.6 + sin(wPos.x * 1.2 - worldTime * 1.3))
               + 0.45 * cos(wPos.y * 5.0 - wPos.x * 2.1 - worldTime * 3.3);
      float wy = cos(wPos.x * 2.3 - worldTime * 2.1 + cos(wPos.y * 1.6 + worldTime * 1.45))
               + 0.45 * sin(wPos.x * 4.6 + wPos.y * 2.2 + worldTime * 2.9);

      // Gentle liquid wave distortion (~1.2–2.2 px), stronger slightly on submerged visuals than solid dry edges
      float amp = (1.05 * max(1.0, cameraPixelRatio * 0.44)) * waterMask;
      vec2 refractOff = vec2(wx, wy * 0.62) * amp * texel;
      vec2 refractUv = clamp(fragmentUv + refractOff, vec2(0.0), vec2(1.0));

      // Waterline guard: never pull above-water air/sky pixels across the water surface!
      vec2 sGrid = worldToGridPos(screenUvToWorld(refractUv));
      ivec2 sCell = ivec2(floor(sGrid));
      float sLiq = fetchTileEmission(sCell).a;
      float sAbove = fetchTileEmission(sCell + ivec2(0, 1)).a;
      bool sampleInWater = (sAbove > 0.08 && sLiq > 0.05) || (sLiq > 0.08 && fract(sGrid.y) <= sLiq + 0.02);

      if (sampleInWater) {
        baseUv = refractUv;
        // Subtle aquatic chromatic dispersion along the refraction ripple
        vec3 refracted;
        refracted.r = texture(sceneTexture, clamp(refractUv + refractOff * 0.26, vec2(0.0), vec2(1.0))).r;
        refracted.g = texture(sceneTexture, refractUv).g;
        refracted.b = texture(sceneTexture, clamp(refractUv - refractOff * 0.26, vec2(0.0), vec2(1.0))).b;
        color = mix(color, refracted, waterMask * 0.94);
      }

      // Organic 2-layer Voronoi web caustics (world-locked, modulated by real local illumination!)
      vec3 localLight = texture(ptLightMap, baseUv).rgb;
      float lightStrength = clamp(luminance(localLight) * 1.15, 0.0, 1.35);
      if (lightStrength > 0.04) {
        vec2 warpedPos = wPos + vec2(wx, wy) * 0.14;
        // Gently stretch along refracted sun angle so the caustic network feels 3D
        vec2 cUv1 = vec2(warpedPos.x * 0.44 + warpedPos.y * 0.10, warpedPos.y * 0.56)
                  + vec2(worldTime * 0.16, -worldTime * 0.08);
        vec2 cUv2 = vec2(warpedPos.x * 0.82 - warpedPos.y * 0.14, warpedPos.y * 0.96)
                  + vec2(-worldTime * 0.22, worldTime * 0.11);

        float webA = causticRidge(cUv1, worldTime * 0.95);
        float webB = causticRidge(cUv2, worldTime * 1.25);
        // Subtle chromatic caustic shimmer (aqua-cyan & warm sunlit crests)
        float webShifted = causticRidge(cUv1 + vec2(0.045, 0.02), worldTime * 0.95);
        float webCombined = webA * 0.68 + webB * 0.42 + (webA * webB) * 0.65;

        // Bright glistening surface meniscus sparkle right under the top waterline
        float meniscus = (cellAboveLiq < 0.06)
            ? exp(-pow((subY - cellLiq) * 16.0, 2.0)) * 0.42
            : 0.0;

        // Slightly more pronounced where caustics play over submerged terrain/walls/entities
        vec3 causticTint = max(localLight, vec3(0.20, 0.55, 0.70));
        vec3 chromaWeb = vec3(webCombined * 0.94, webCombined * 1.04, mix(webCombined, webShifted, 0.55) * 1.14);
        float causticIntensity = (0.19 + 0.09 * fgSolid) * waterMask * lightStrength;
        color += (chromaWeb * causticIntensity + vec3(0.75, 0.96, 1.05) * (meniscus * lightStrength * waterMask)) * causticTint;
      }
    }
  }

  // 1) Gentle Peripheral / Tilt-Shift Lens Softness ONLY at the very outer screen borders
  // Central ~78% of the screen stays 100% razor-sharp for gameplay, background walls, mining, and combat.
  if (ptEdgeBlur > 0.01) {
    vec2 centered = (fragmentUv - vec2(0.5)) * vec2(1.75, 2.05);
    float edgeDist = length(centered);
    float edgeMask = smoothstep(0.82, 1.42, edgeDist);
    if (edgeMask > 0.005) {
      float blurR = edgeMask * ptEdgeBlur * 1.65 * max(1.0, cameraPixelRatio * 0.35);
      vec2 stepUv = texel * blurR;
      vec3 blurred = color * 0.36
        + texture(sceneTexture, clamp(baseUv + vec2( stepUv.x,  stepUv.y), vec2(0.0), vec2(1.0))).rgb * 0.16
        + texture(sceneTexture, clamp(baseUv + vec2(-stepUv.x,  stepUv.y), vec2(0.0), vec2(1.0))).rgb * 0.16
        + texture(sceneTexture, clamp(baseUv + vec2( stepUv.x, -stepUv.y), vec2(0.0), vec2(1.0))).rgb * 0.16
        + texture(sceneTexture, clamp(baseUv + vec2(-stepUv.x, -stepUv.y), vec2(0.0), vec2(1.0))).rgb * 0.16;
      color = mix(color, blurred, clamp(edgeMask * 0.65, 0.0, 0.65));
    }
  }

  // 2) Dual-Ring HDR Bloom (blooms bright day sky, sunset horizon, torches, lava, and emissives!)
  if (ptBloomIntensity > 0.002) {
    float scale = max(1.0, cameraPixelRatio * 0.85);
    // Keep bloom threshold above normal sunlit snow/clouds so only true bright highlights glow
    float skyDayBoost = (!inSpace && skyAlpha > 0.1) ? (0.04 * clamp(dayLevel, 0.0, 1.0)) : 0.0;
    float effThreshold = max(0.76, ptBloomThreshold - skyDayBoost);

    const vec2 ring1[4] = vec2[4](
      vec2( 1.8,  1.8), vec2(-1.8,  1.8),
      vec2( 1.8, -1.8), vec2(-1.8, -1.8)
    );
    const vec2 ring2[4] = vec2[4](
      vec2( 5.0,  0.0), vec2(-5.0,  0.0),
      vec2( 0.0,  5.0), vec2( 0.0, -5.0)
    );

    vec3 bloom = extractBright(color, effThreshold) * 0.22;
    for (int i = 0; i < 4; ++i) {
      vec3 s1 = texture(sceneTexture, clamp(baseUv + ring1[i] * texel * scale, vec2(0.0), vec2(1.0))).rgb;
      vec3 s2 = texture(sceneTexture, clamp(baseUv + ring2[i] * texel * scale, vec2(0.0), vec2(1.0))).rgb;
      bloom += extractBright(s1, effThreshold) * 0.13;
      bloom += extractBright(s2, effThreshold) * 0.065;
    }

    color += bloom * ptBloomIntensity;
  }

  // 3) Silky 5-tap upsampled World-Space + Crepuscular Volumetric Light Shafts
  //    Full-res sloped foreground mask keeps shafts crisp against solid roofs, walls, and cliffs!
  if (ptLightShafts > 0.005 && fancyLightingEnabled && !worldFullbright && !inSpace) {
    vec2 sTexel = 1.0 / max(ptShaftsTexSize, vec2(1.0));
    vec2 d = sTexel * 1.15;
    vec3 shafts = texture(ptShaftsTex, baseUv).rgb * 0.36
      + texture(ptShaftsTex, clamp(baseUv + vec2( d.x,  d.y), vec2(0.0), vec2(1.0))).rgb * 0.16
      + texture(ptShaftsTex, clamp(baseUv + vec2(-d.x,  d.y), vec2(0.0), vec2(1.0))).rgb * 0.16
      + texture(ptShaftsTex, clamp(baseUv + vec2( d.x, -d.y), vec2(0.0), vec2(1.0))).rgb * 0.16
      + texture(ptShaftsTex, clamp(baseUv + vec2(-d.x, -d.y), vec2(0.0), vec2(1.0))).rgb * 0.16;

    // Keep volumetric rays rich in air/windows/water with just a subtle grazing veil over foreground faces
    float shaftMask = mix(1.0, 0.10, fgSolid);
    color += shafts * shaftMask;
  }

  color = softFilmicToneMap(max(color, vec3(0.0)));
  outColor = vec4(color, scene.a);
}
