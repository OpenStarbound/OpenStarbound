#version 140

#include "/rendering/lib/worldspace.glsl"

uniform sampler2D sceneTexture;
uniform vec2 sceneTextureSize;
uniform sampler2D ptShaftsTex;
uniform vec2 ptShaftsTexSize;

uniform float ptBloomIntensity;
uniform float ptBloomThreshold;
uniform float ptEdgeBlur;
uniform float ptLightShafts;
uniform float ptHighlightCap;

in vec2 fragmentUv;
in vec2 fragmentWorldPosition;

out vec4 outColor;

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
  vec4 scene = texture(sceneTexture, fragmentUv);
  vec3 color = scene.rgb;
  vec2 texel = 1.0 / max(sceneTextureSize, vec2(1.0));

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
        + texture(sceneTexture, clamp(fragmentUv + vec2( stepUv.x,  stepUv.y), vec2(0.0), vec2(1.0))).rgb * 0.16
        + texture(sceneTexture, clamp(fragmentUv + vec2(-stepUv.x,  stepUv.y), vec2(0.0), vec2(1.0))).rgb * 0.16
        + texture(sceneTexture, clamp(fragmentUv + vec2( stepUv.x, -stepUv.y), vec2(0.0), vec2(1.0))).rgb * 0.16
        + texture(sceneTexture, clamp(fragmentUv + vec2(-stepUv.x, -stepUv.y), vec2(0.0), vec2(1.0))).rgb * 0.16;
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
      vec3 s1 = texture(sceneTexture, clamp(fragmentUv + ring1[i] * texel * scale, vec2(0.0), vec2(1.0))).rgb;
      vec3 s2 = texture(sceneTexture, clamp(fragmentUv + ring2[i] * texel * scale, vec2(0.0), vec2(1.0))).rgb;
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
    vec3 shafts = texture(ptShaftsTex, fragmentUv).rgb * 0.36
      + texture(ptShaftsTex, clamp(fragmentUv + vec2( d.x,  d.y), vec2(0.0), vec2(1.0))).rgb * 0.16
      + texture(ptShaftsTex, clamp(fragmentUv + vec2(-d.x,  d.y), vec2(0.0), vec2(1.0))).rgb * 0.16
      + texture(ptShaftsTex, clamp(fragmentUv + vec2( d.x, -d.y), vec2(0.0), vec2(1.0))).rgb * 0.16
      + texture(ptShaftsTex, clamp(fragmentUv + vec2(-d.x, -d.y), vec2(0.0), vec2(1.0))).rgb * 0.16;

    vec2 gridPos = worldToGridPos(fragmentWorldPosition);
    float fgSolid = fetchSlopedOpticalAt(gridPos).a > 0.72 ? 1.0 : 0.0;
    // Keep volumetric rays rich in air/windows/water with just a subtle grazing veil over foreground faces
    float shaftMask = mix(1.0, 0.10, fgSolid);
    color += shafts * shaftMask;
  }

  color = softFilmicToneMap(max(color, vec3(0.0)));
  outColor = vec4(color, scene.a);
}
