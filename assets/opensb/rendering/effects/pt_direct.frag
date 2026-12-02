#version 140

#include "/rendering/lib/worldspace.glsl"

uniform sampler2D prevDirect;
uniform vec2 prevDirectSize;

uniform float ptSpectralDispersion;
uniform float ptPenetrationScale;
uniform float ptBounceIntensity;
uniform int ptSimplifiedLighting;

in vec2 fragmentUv;
in vec2 fragmentWorldPosition;

out vec4 outColor;
out vec4 outColor1;

vec3 fetchPrevDirect(ivec2 prevCell) {
  ivec2 pSize = ivec2(prevDirectSize + vec2(0.5));
  if (prevCell.x < 0 || prevCell.y < 0 || prevCell.x >= pSize.x || prevCell.y >= pSize.y)
    return vec3(0.0);
  return texelFetch(prevDirect, prevCell, 0).rgb;
}

void main() {
  ivec2 cell = ivec2(floor(gl_FragCoord.xy));
  vec2 gridPos = vec2(cell) + vec2(0.5);

  vec4 selfOpt = fetchTileOptical(cell);
  vec4 selfBg  = fetchTileBackground(cell);
  vec4 selfEmit = fetchTileEmission(cell);

  // 1) Direct dynamic lights with exact spectral DDA transmittance
  //    In Simplified mode, split top 5 Hero lights from secondary Fill lights (slots 5..15) so pt_trace
  //    only needs to raymarch the top 5 at 1/3-res and composites slots 5..15 from outColor1 (ptDirectFill)!
  vec3 direct = vec3(0.0);
  vec3 fillDirect = vec3(0.0);
  vec3 particleAccum = vec3(0.0);
  vec3 fillParticle = vec3(0.0);
  int count = min(lightCount, 128);

  if (ptSimplifiedLighting != 0 && count > 0) {
    int clusterIdx[16];
    float clusterFade[16];
    fetchClusterLights(gridPos, clusterIdx, clusterFade);
    for (int slot = 0; slot < 16; ++slot) {
      int idx = clusterIdx[slot];
      if (idx < 0 || idx >= count)
        break;
      float edgeFade = clusterFade[slot];
      if (edgeFade <= 0.001)
        continue;
      WorldLight l = fetchWorldLight(idx);
      vec2 targetPos;
      float areaW;
      resolveAreaLightTarget(l, gridPos, targetPos, areaW);
      vec2 toLight = targetPos - gridPos;
      float distSq = dot(toLight, toLight);
      if (distSq >= l.radius * l.radius)
        continue;

      float dist = sqrt(distSq);
      float atten = computeLightAttenuation(l, toLight, dist, distSq) * areaW * edgeFade;
      if (atten * l.intensity < 0.003)
        continue;

      vec3 trans = traceSpectralTransmittance(gridPos, targetPos, ptSpectralDispersion, ptPenetrationScale, 36);
      vec3 contrib = l.color * atten * trans;

      if (l.flags > 2.5) {
        particleAccum = max(particleAccum, contrib) + min(particleAccum, contrib) * 0.25;
        if (slot >= 5)
          fillParticle = max(fillParticle, contrib) + min(fillParticle, contrib) * 0.25;
      } else {
        direct += contrib;
        if (slot >= 5)
          fillDirect += contrib;
      }
    }
  } else {
    for (int i = 0; i < count; ++i) {
      WorldLight l = fetchWorldLight(i);
      vec2 targetPos;
      float areaW;
      resolveAreaLightTarget(l, gridPos, targetPos, areaW);
      vec2 toLight = targetPos - gridPos;
      float distSq = dot(toLight, toLight);
      if (distSq >= l.radius * l.radius)
        continue;

      float dist = sqrt(distSq);
      float atten = computeLightAttenuation(l, toLight, dist, distSq) * areaW;
      if (atten * l.intensity < 0.003)
        continue;

      vec3 trans = traceSpectralTransmittance(gridPos, targetPos, ptSpectralDispersion, ptPenetrationScale, 36);
      vec3 contrib = l.color * atten * trans;

      if (l.flags > 2.5) {
        particleAccum = max(particleAccum, contrib) + min(particleAccum, contrib) * 0.25;
      } else {
        direct += contrib;
      }
    }
  }
  direct += particleAccum;

  // 2) Omnidirectional open-sky & diffusing window emitter injection + angled sunbeam
  vec3 sky = evaluateSkyContribution(gridPos, sunDirection, ptSpectralDispersion, ptPenetrationScale, 22);
  float cellWorldY = tileGridOrigin.y + gridPos.y;
  float aboveGround = smoothstep(undergroundLevel - 4.0, undergroundLevel + 2.0, cellWorldY);
  if (aboveGround > 0.01 && selfBg.a < 0.92 && selfOpt.a < 0.70) {
    // Open sky & glass windows act as true omnidirectional diffuse emitters inside the GI cache!
    // Weight sloped glass/window corners by their triangular area so corners don't over-emit like full squares.
    int bgMask = int(fetchTileShape(cell).g * 255.0 + 0.5);
    float areaWeight = ((bgMask & 15) != 0) ? 0.50 : (((bgMask & 240) != 0) ? 0.82 : 1.0);
    vec3 winTint = (selfBg.a < 0.08)
        ? vec3(1.0)
        : mix(vec3(1.0), max(selfBg.rgb, vec3(0.25)), 0.65) * 0.75;
    sky = max(sky, environmentLight * winTint * (0.72 * aboveGround * areaWeight));
  }

  // 3) Tile self-emission (lava, glowing ores, neon, bioluminescence)
  vec3 emit = selfEmit.rgb * 1.35;

  // 4) Recursive infinite-bounce GI cache feedback (reprojected by tileGridOriginDelta!)
  ivec2 originShift = ivec2(round(tileGridOriginDelta));
  vec3 multiBounce = vec3(0.0);
  float bounceW = 0.0;

  if (ptBounceIntensity > 0.01 && prevDirectSize.x > 1.0 && prevDirectSize.y > 1.0) {
    const ivec2 offsets[8] = ivec2[8](
      ivec2( 1,  0), ivec2(-1,  0), ivec2( 0,  1), ivec2( 0, -1),
      ivec2( 1,  1), ivec2(-1,  1), ivec2( 1, -1), ivec2(-1, -1)
    );
    const float weights[8] = float[8](
      1.0, 1.0, 1.0, 1.0,
      0.70, 0.70, 0.70, 0.70
    );

    for (int k = 0; k < 8; ++k) {
      ivec2 nCell = cell + offsets[k];
      if (!isCellInGrid(nCell))
        continue;
      vec3 prevRad = fetchPrevDirect(nCell + originShift);
      if (max(prevRad.r, max(prevRad.g, prevRad.b)) < 0.002)
        continue;

      vec4 nOpt = fetchTileOptical(nCell);
      vec4 nAlb = fetchTileAlbedo(nCell);
      vec4 nBg  = fetchTileBackground(nCell);

      vec3 transfer = vec3(1.0);
      if (nOpt.a >= 0.70) {
        vec3 s = shapeSpectralAbsorption(nOpt.rgb, nOpt.a, ptSpectralDispersion, ptPenetrationScale);
        vec3 bounceTint = nAlb.rgb * (0.36 + 0.48 * nAlb.a);
        vec3 penetrateTint = exp(-s * 0.80) * 0.50;
        transfer = (selfOpt.a >= 0.70) ? penetrateTint : bounceTint;
      } else if (nOpt.a > 0.01) {
        vec3 s = shapeSpectralAbsorption(nOpt.rgb, nOpt.a, ptSpectralDispersion, ptPenetrationScale);
        transfer = exp(-s * 0.72) * mix(vec3(1.0), max(nAlb.rgb, vec3(0.25)), 0.38);
      } else {
        vec3 bgTint = (nBg.a > 0.5) ? mix(vec3(1.0), max(nBg.rgb, vec3(0.32)), 0.22) : vec3(1.0);
        transfer = bgTint * 0.84;
      }

      multiBounce += prevRad * transfer * weights[k];
      bounceW += weights[k];
    }
  }

  if (bounceW > 0.0)
    multiBounce /= bounceW;

  // Strictly energy-conserving multi-bounce feedback (< 0.65 -> infinite bounces, zero runaway!)
  float feedbackGain = clamp(ptBounceIntensity * 0.46, 0.0, 0.65);
  vec3 totalRadiance = direct + sky + emit + multiBounce * feedbackGain;

  outColor = vec4(clamp(totalRadiance, vec3(0.0), vec3(10.0)), 1.0);
  outColor1 = vec4(clamp(fillDirect + fillParticle, vec3(0.0), vec3(10.0)), 1.0);
}
