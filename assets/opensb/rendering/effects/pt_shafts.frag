#version 140

#include "/rendering/lib/worldspace.glsl"

uniform sampler2D sceneTexture;

uniform float ptLightShafts;
uniform float ptShaftLength;
uniform float ptPenetrationScale;
uniform float ptSpectralDispersion;

in vec2 fragmentUv;
in vec2 fragmentWorldPosition;

out vec4 outColor;

void main() {
  float shaftStrength = clamp(ptLightShafts, 0.0, 2.0);
  if (shaftStrength <= 0.005 || inSpace || skyAlpha <= 0.01 || worldFullbright || !fancyLightingEnabled) {
    outColor = vec4(0.0);
    return;
  }

  vec2 worldPos = fragmentWorldPosition;
  vec2 gridPos = worldToGridPos(worldPos);

  // Fade sunlight shafts cleanly deep underground while preserving surface cave-mouth beams
  float aboveGround = smoothstep(undergroundLevel - 28.0, undergroundLevel + 6.0, worldPos.y);
  float envActivity = clamp(skyAlpha, 0.0, 1.0) * aboveGround;
  if (envActivity <= 0.002) {
    outColor = vec4(0.0);
    return;
  }

  float dayF = clamp(dayLevel, 0.0, 1.0);
  float distToDusk = abs(dayCycle - 2.0);
  float distToDawn = min(dayCycle, 4.0 - dayCycle);
  float sunsetF = max(exp(-distToDusk * distToDusk * 2.4), exp(-distToDawn * distToDawn * 2.8));

  // World-space-anchored interleaved gradient noise (zero temporal flicker & zero camera-pan crawl!)
  vec2 worldNoiseCoord = mod(floor(worldPos * 4.0), 512.0);
  float ign = fract(52.9829189 * fract(dot(worldNoiseCoord, vec2(0.06711056, 0.00583715))));

  float localBgOpacity = sampleSmoothBackground(gridPos).a;
  float localLiquid = clamp(fetchTileEmission(ivec2(floor(gridPos))).a, 0.0, 1.0);

  // =========================================================================
  // 1) WORLD-SPACE VOLUMETRIC SHAFTS (Windows, Stained Glass, Cave Skylights,
  //    Ruin Interiors & Piecewise Snell-Refracted Underwater Caustic Shafts)
  // =========================================================================
  // Smooth, C1-continuous diagonal shaft angle (no noon kink or vertical bars)
  float smoothAbsX = sqrt(sunDirection.x * sunDirection.x + 0.04);
  float slantX = sunDirection.x * 0.92 + 0.30 * max(1.0 - smoothAbsX, 0.0);
  vec2 airShaftDir = normalize(vec2(slantX, max(sunDirection.y, 0.38)));
  // Snell's-law refracted direction used ONLY while stepping inside water/liquid
  vec2 waterShaftDir = normalize(vec2(airShaftDir.x * 0.62, max(airShaftDir.y, 0.78)));

  // Only activate tile-grid shafts inside rooms/caves (background walls) or inside liquids.
  // Wide-open outdoor air uses smooth crepuscular rays (Part 2) so there are zero blocky tile ghosts!
  float shelter = max(smoothstep(0.06, 0.85, localBgOpacity), smoothstep(0.05, 0.40, localLiquid));

  vec3 worldShaft = vec3(0.0);
  if (shelter > 0.02) {
    const int WS_STEPS = 28;
    float lenScale = clamp(ptShaftLength, 0.5, 2.5);
    float maxDist = 24.0 * lenScale;
    float stepLen = maxDist / float(WS_STEPS);
    float decayRate = 0.115 / lenScale;
    float penInv = 1.0 / max(ptPenetrationScale, 0.35);
    float disp = clamp(ptSpectralDispersion, 0.0, 2.0);

    vec3 transmittance = vec3(1.0);
    vec3 accum = vec3(0.0);
    // Start with jittered fractional step along the local medium's ray direction
    vec2 curDir = (localLiquid > 0.15) ? waterShaftDir : airShaftDir;
    vec2 p = gridPos + curDir * (ign * stepLen);
    float t = ign * stepLen;

    for (int i = 0; i < WS_STEPS; ++i) {
      ivec2 cell = ivec2(floor(p));
      if (!isCellInGrid(cell))
        break;

      // Piecewise Snell refraction: bend ONLY while inside water, then resume exact air angle at the waterline!
      float stepLiquid = fetchTileEmission(cell).a;
      curDir = (stepLiquid > 0.15) ? waterShaftDir : airShaftDir;

      vec4 opt = fetchSlopedOpticalAt(p);
      float optClass = opt.a;

      if (optClass > 0.72) {
        // Opaque roof, wall, floor, cliff, or closed door cleanly terminates the shaft
        transmittance *= exp(-vec3(3.6) * stepLen);
        if (max(transmittance.r, max(transmittance.g, transmittance.b)) < 0.02)
          break;
      } else if (optClass > 0.04) {
        // Colored glass, slime, crystal, or water: Beer-Lambert chromatic shaft tinting!
        vec3 sigma = opt.rgb * (0.48 * penInv);
        float avgS = (sigma.r + sigma.g + sigma.b) * 0.333333;
        sigma = mix(vec3(avgS), sigma, disp);
        transmittance *= exp(-sigma * stepLen * 0.78);
      }

      // Slope-aware sky aperture (fast single-tap fetch inside the march)
      vec4 bg = fetchSlopedBackgroundAt(p);
      float bgOp = bg.a;
      float skyOpen = clamp(1.0 - bgOp, 0.0, 1.0);

      // Background stained-glass / translucent window tinting
      if (bgOp > 0.05 && bgOp < 0.65) {
        transmittance = mix(transmittance, transmittance * clamp(bg.rgb * 1.45 + 0.15, vec3(0.0), vec3(1.35)), 0.35);
      }

      if (skyOpen > 0.05) {
        float w = exp(-t * decayRate) * skyOpen;
        accum += transmittance * w;
      }

      p += curDir * stepLen;
      t += stepLen;
    }

    // Normalize integral so peak indoor window / cave shaft stays balanced across shaft lengths
    accum /= (6.8 * (0.75 + 0.35 * lenScale));

    // Angle-independent, world-seamless slow atmospheric dust-mote drift (constant speed at all sun angles!)
    vec2 wp = worldPos * 0.35;
    float drift1 = sin(wp.x * 1.35 + wp.y * 0.85 + worldTime * 0.14);
    float drift2 = cos(wp.x * 0.65 - wp.y * 1.15 - worldTime * 0.09);
    float modulation = 0.86 + 0.14 * (drift1 * drift2);
    if (localLiquid > 0.08) {
      // Organic multi-harmonic dappled underwater sunbeam columns (constant speed at all sun angles!)
      float w1 = sin(wp.x * 2.40 + wp.y * 0.65 + worldTime * 0.55 + sin(wp.y * 0.70 - worldTime * 0.35));
      float w2 = sin(wp.x * 4.80 - wp.y * 1.10 - worldTime * 0.80);
      float w3 = cos(wp.x * 7.60 + wp.y * 1.45 + worldTime * 1.05);
      float dappled = 0.58 + 0.50 * pow(clamp(0.5 + 0.5 * (0.52 * w1 + 0.32 * w2 + 0.16 * w3), 0.0, 1.0), 1.65);
      modulation = mix(modulation, dappled * 1.15, localLiquid);
    }

    vec3 warmDay = vec3(1.12, 1.04, 0.88);
    vec3 warmSunset = vec3(1.48, 0.76, 0.34);
    vec3 coolMoon = vec3(0.45, 0.62, 0.96);
    vec3 tint = mix(mix(coolMoon * 0.32, warmDay, dayF), warmSunset, sunsetF * 0.78);
    vec3 sunEnergy = max(sunColor, environmentLight);

    // Subtle visibility at night for moonlit cave openings, rich & luminous during day/sunset
    float timeWeight = mix(0.24, 1.0, max(dayF, sunsetF * 0.90));
    worldShaft = accum * sunEnergy * tint * (shelter * modulation * timeWeight * 0.35);
  }

  // =========================================================================
  // 2) CREPUSCULAR GOD RAYS FROM THE REAL SUN (Trees, Foliage, Clouds, Ruins)
  // =========================================================================
  vec3 crepuscular = vec3(0.0);
  float sunVis = clamp(sunVisible, 0.0, 1.0);
  float crepTimeWeight = max(dayF * 0.78, sunsetF * 1.20);
  float outdoorMask = clamp(1.0 - localBgOpacity * 0.92, 0.0, 1.0);

  if (sunVis > 0.01 && crepTimeWeight > 0.02 && outdoorMask > 0.02) {
    float aspect = worldScreenSize.x / max(worldScreenSize.y, 0.001);
    vec2 toSun = sunScreenUv - fragmentUv;
    float screenSunDist = length(vec2(toSun.x * aspect, toSun.y));
    float sunProximity = smoothstep(1.50, 0.04, screenSunDist) * sunVis;

    if (sunProximity > 0.005) {
      const int CR_STEPS = 16;
      float marchLen = min(length(toSun), 0.60);
      vec2 stepUv = (toSun / max(length(toSun), 1e-4)) * (marchLen / float(CR_STEPS));

      vec3 raySum = vec3(0.0);
      float decay = 1.0;

      for (int i = 0; i < CR_STEPS; ++i) {
        vec2 sUv = fragmentUv + stepUv * (float(i) + ign);
        if (sUv.x < 0.0 || sUv.x > 1.0 || sUv.y < 0.0 || sUv.y > 1.0)
          break;

        // World-space gate: only true open-sky pixels (never indoor white walls or torches!) emit crepuscular rays
        ivec2 sCell = ivec2(floor(worldToGridPos(screenUvToWorld(sUv))));
        float sFgOpaque = fetchTileOptical(sCell).a > 0.65 ? 1.0 : 0.0;
        float sBgOp = fetchTileBackground(sCell).a;
        if (sFgOpaque < 0.5 && sBgOp < 0.35) {
          vec3 sc = texture(sceneTexture, sUv).rgb;
          float lum = max(sc.r, max(sc.g, sc.b));
          // Tree canopies, leaves, mountains, ruins & silhouettes are darker than bright sky -> crisp god rays!
          float skyEmit = smoothstep(0.45, 1.02, lum);
          raySum += sc * (skyEmit * decay);
        }
        decay *= 0.915;
      }

      raySum /= float(CR_STEPS);

      // Gentle radial falloff so the sun disc itself isn't over-blown while rays stretch through canopies
      float radialFade = mix(0.65, 1.0, smoothstep(0.02, 0.22, screenSunDist)) * sunProximity;
      vec3 crepTint = mix(vec3(1.08, 1.02, 0.92), vec3(1.38, 0.78, 0.42), sunsetF * 0.75);
      crepuscular = raySum * crepTint * (radialFade * crepTimeWeight * outdoorMask * 0.30);
    }
  }

  vec3 totalShafts = (worldShaft + crepuscular) * (shaftStrength * envActivity);
  // Soft cap so shafts stay dreamy and volumetric without ever clipping to flat white
  totalShafts = totalShafts / (vec3(1.0) + totalShafts * 1.35);

  outColor = vec4(max(totalShafts, vec3(0.0)), 1.0);
}
