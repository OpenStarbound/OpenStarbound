#version 140

#include "/rendering/lib/worldspace.glsl"

uniform sampler2D bgSceneTex;
uniform vec2 bgSceneSize;
uniform float ptDepthBlur;

in vec2 fragmentUv;
in vec2 fragmentWorldPosition;

out vec4 outColor;

// Runs at RenderStage::PostParallax — ONLY sky & distant parallax layers have been drawn!
// Direct background props (trees, fences, bushes), background wall tiles, entities, and foreground tiles
// are all rendered AFTER this pass so they stay 100% razor-sharp!
void main() {
  vec4 center = texture(bgSceneTex, fragmentUv);
  if (ptDepthBlur <= 0.01) {
    outColor = center;
    return;
  }

  float blurPx = clamp(ptDepthBlur, 0.0, 2.0) * 1.45 * max(1.0, cameraPixelRatio * 0.40);
  vec2 texel = blurPx / max(bgSceneSize, vec2(1.0));

  // Subtle 9-tap circular bokeh blur on distant sky & parallax scenery
  const vec2 ring[8] = vec2[8](
    vec2( 1.0,  0.0), vec2(-1.0,  0.0),
    vec2( 0.0,  1.0), vec2( 0.0, -1.0),
    vec2( 0.707,  0.707), vec2(-0.707,  0.707),
    vec2( 0.707, -0.707), vec2(-0.707, -0.707)
  );

  vec3 accum = center.rgb * 0.28;
  for (int i = 0; i < 8; ++i) {
    vec2 uv = clamp(fragmentUv + ring[i] * texel, vec2(0.0), vec2(1.0));
    accum += texture(bgSceneTex, uv).rgb * 0.09;
  }

  // Whisper of atmospheric aerial perspective on distant planet parallax
  float aboveGround = smoothstep(undergroundLevel - 6.0, undergroundLevel + 6.0, fragmentWorldPosition.y);
  if (!inSpace && aboveGround > 0.01) {
    float distToDusk = abs(dayCycle - 2.0);
    float distToDawn = min(dayCycle, 4.0 - dayCycle);
    float sunsetFactor = max(exp(-distToDusk * distToDusk * 2.5), exp(-distToDawn * distToDawn * 2.8));
    vec3 hazeColor = mix(environmentLight * 0.95 + vec3(0.05, 0.09, 0.16), vec3(1.05, 0.52, 0.28), sunsetFactor * 0.65);
    float hazeStrength = clamp(0.06 * ptDepthBlur * aboveGround * skyAlpha, 0.0, 0.16);
    accum = mix(accum, hazeColor, hazeStrength);
  }

  outColor = vec4(accum, center.a);
}
