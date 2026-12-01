#version 140

#include "/rendering/lib/worldspace.glsl"

uniform sampler2D ptTraceTex;
uniform vec2 ptTraceSize;
uniform sampler2D ptHistoryTex;

uniform float ptTemporalBlend;

in vec2 fragmentUv;
in vec2 fragmentWorldPosition;

out vec4 outColor;

void main() {
  vec2 texel = 1.0 / max(ptTraceSize, vec2(1.0));
  vec4 currSample = texture(ptTraceTex, fragmentUv);
  vec3 currColor = currSample.rgb;
  float currSig = currSample.a;

  if (frameIndex <= 1 || ptTemporalBlend <= 0.001) {
    outColor = currSample;
    return;
  }

  // World-space temporal reprojection (handles camera pan, zoom, and planet X-wrapping!)
  vec2 prevUv = worldToPrevScreenUv(fragmentWorldPosition);
  bool inBounds = prevUv.x > texel.x && prevUv.x < (1.0 - texel.x)
               && prevUv.y > texel.y && prevUv.y < (1.0 - texel.y);
  if (!inBounds) {
    outColor = currSample;
    return;
  }

  vec4 prevSample = texture(ptHistoryTex, prevUv);
  vec3 prevColor = prevSample.rgb;

  // Use nearest-texel lookup for optical occupancy signature so bilinear filtering during camera pan
  // never creates false disocclusion resets across tile borders!
  ivec2 maxHist = max(ivec2(0), ivec2(ptTraceSize + vec2(0.5)) - ivec2(1));
  ivec2 prevTexel = clamp(ivec2(floor(prevUv * ptTraceSize)), ivec2(0), maxHist);
  float prevSig = texelFetch(ptHistoryTex, prevTexel, 0).a;

  // Smooth disocclusion weight: only resets history when solid geometry actually appears/disappears (mined/placed)
  float sigDiff = abs(currSig - prevSig);
  float disoccKeep = 1.0 - smoothstep(0.42, 0.80, sigDiff);
  if (disoccKeep <= 0.01) {
    outColor = currSample;
    return;
  }

  // Variance-guided 3x3 neighborhood clamping in YCoCg space (prevents ghosting on moving lights without pan flicker!)
  vec3 m1 = vec3(0.0);
  vec3 m2 = vec3(0.0);
  float wSum = 0.0;

  for (int dy = -1; dy <= 1; ++dy) {
    for (int dx = -1; dx <= 1; ++dx) {
      vec4 nSample = texture(ptTraceTex, clamp(fragmentUv + vec2(float(dx), float(dy)) * texel, vec2(0.0), vec2(1.0)));
      float optCompat = 1.0 - smoothstep(0.30, 0.70, abs(nSample.a - currSig)) * 0.80;
      vec3 ycc = rgbToYCoCg(nSample.rgb);
      m1 += ycc * optCompat;
      m2 += (ycc * ycc) * optCompat;
      wSum += optCompat;
    }
  }

  vec3 mean = m1 / max(wSum, 1e-4);
  vec3 variance = max(m2 / max(wSum, 1e-4) - mean * mean, vec3(0.0));
  vec3 stddev = sqrt(variance);

  const float gamma = 1.95;
  vec3 boxMin = mean - stddev * gamma;
  vec3 boxMax = mean + stddev * gamma;

  vec3 prevYcc = rgbToYCoCg(prevColor);
  vec3 clampedPrevYcc = clamp(prevYcc, boxMin, boxMax);
  vec3 clampedPrev = max(yCoCgToRgb(clampedPrevYcc), vec3(0.0));

  // Keep full temporal stability while panning (world-space reprojection already tracks camera movement!)
  float historyWeight = clamp(ptTemporalBlend * disoccKeep, 0.0, 0.94);

  vec3 blended = mix(currColor, clampedPrev, historyWeight);
  outColor = vec4(max(blended, vec3(0.0)), currSig);
}

