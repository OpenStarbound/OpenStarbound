#version 140

#include "/rendering/lib/worldspace.glsl"

uniform sampler2D ptTemporalTex;
uniform vec2 ptTemporalSize;

uniform float ptDenoiseStrength;

in vec2 fragmentUv;
in vec2 fragmentWorldPosition;

out vec4 outColor;

void main() {
  vec4 centerSample = texture(ptTemporalTex, fragmentUv);
  if (ptDenoiseStrength <= 0.01) {
    outColor = vec4(centerSample.rgb, 1.0);
    return;
  }

  vec2 texel = 1.0 / max(ptTemporalSize, vec2(1.0));
  vec2 worldStepPerTexel = worldScreenSize * texel;

  vec2 centerGridPos = worldToGridPos(fragmentWorldPosition);
  vec4 centerOpt = fetchSlopedOpticalAt(centerGridPos);
  vec4 centerBg = fetchSlopedBackgroundAt(centerGridPos);
  float centerLum = luminance(centerSample.rgb);

  // Fast 13-tap wide à-trous cross-bilateral filter (2x faster than 5x5 + smoother gradients across blocks!)
  const vec2 offsets[12] = vec2[12](
    vec2( 1.0,  0.0), vec2(-1.0,  0.0), vec2( 0.0,  1.0), vec2( 0.0, -1.0),
    vec2( 1.0,  1.0), vec2(-1.0,  1.0), vec2( 1.0, -1.0), vec2(-1.0, -1.0),
    vec2( 2.2,  0.0), vec2(-2.2,  0.0), vec2( 0.0,  2.2), vec2( 0.0, -2.2)
  );
  const float spatialW[12] = float[12](
    0.85, 0.85, 0.85, 0.85,
    0.62, 0.62, 0.62, 0.62,
    0.38, 0.38, 0.38, 0.38
  );

  float radius = mix(0.75, 1.85, clamp(ptDenoiseStrength, 0.0, 1.5) / 1.5);
  vec3 accum = centerSample.rgb;
  float wSum = 1.0;

  bool centerOpaque = centerOpt.a >= 0.70;
  float lumWeightScale = 3.2 / max(ptDenoiseStrength, 0.25);

  for (int i = 0; i < 12; ++i) {
    vec2 off = offsets[i] * radius;
    vec2 uv = clamp(fragmentUv + off * texel, vec2(0.0), vec2(1.0));
    vec3 sRgb = texture(ptTemporalTex, uv).rgb;

    // Gentle optical edge-stopping:
    //   - Translucent / air / liquids blend smoothly (no blocky window/water edges!)
    //   - Opaque wall boundaries stay gently soft so penetrating light looks buttery smooth,
    //     only clamping hard across thick metal/obsidian transitions!
    vec2 sampleGridPos = centerGridPos + off * worldStepPerTexel;
    vec4 sampleOpt = fetchSlopedOpticalAt(sampleGridPos);
    vec4 sampleBg = fetchSlopedBackgroundAt(sampleGridPos);
    bool sampleOpaque = sampleOpt.a >= 0.70;

    float opticalEdge = 1.0;
    if (centerOpaque != sampleOpaque) {
      float maxClass = max(centerOpt.a, sampleOpt.a);
      opticalEdge = mix(0.55, 0.14, clamp((maxClass - 0.70) / 0.30, 0.0, 1.0));
    }
    // Preserve crisp diagonal/octagonal window aperture edges in background walls
    float bgDiff = abs(centerBg.a - sampleBg.a);
    opticalEdge *= mix(1.0, 0.45, smoothstep(0.35, 0.85, bgDiff));

    float sLum = luminance(sRgb);
    float lumDiff = abs(centerLum - sLum) / (0.24 + max(centerLum, sLum));
    float lumEdge = exp(-(lumDiff * lumDiff) * lumWeightScale);

    float w = spatialW[i] * opticalEdge * lumEdge;
    accum += sRgb * w;
    wSum += w;
  }

  vec3 denoised = accum / max(wSum, 1e-4);
  outColor = vec4(max(denoised, vec3(0.0)), 1.0);
}
