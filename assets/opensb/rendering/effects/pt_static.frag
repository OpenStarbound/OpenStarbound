#version 140

#include "/rendering/lib/worldspace.glsl"

uniform sampler2D worldStaticLights;
uniform int staticLightCount;

uniform float ptSpectralDispersion;
uniform float ptPenetrationScale;
uniform float ptSoftShadowScale;
uniform int ptSimplifiedStaticLighting;

in vec2 fragmentUv;
in vec2 fragmentWorldPosition;

out vec4 outColor;

WorldLight fetchStaticLight(int index) {
  vec4 p0 = texelFetch(worldStaticLights, ivec2(0, index), 0);
  vec4 p1 = texelFetch(worldStaticLights, ivec2(1, index), 0);
  vec4 p2 = texelFetch(worldStaticLights, ivec2(2, index), 0);
  vec4 p3 = texelFetch(worldStaticLights, ivec2(3, index), 0);
  WorldLight l;
  l.gridPos = p0.xy;
  l.radius = p0.z;
  l.flags = p0.w;
  l.color = p1.rgb;
  l.intensity = p1.a;
  l.beamDir = p2.xy;
  l.pointBeam = p2.z;
  l.beamAmbience = p2.w;
  l.emitterRadius = p3.x;
  l.areaHalf = p3.zw;
  return l;
}

void main() {
  // 4x tile resolution (each texel is 0.25 x 0.25 tiles = 2x2 Starbound pixels), world-locked to tileGridOrigin!
  vec2 gridPos = gl_FragCoord.xy * 0.25;
  ivec2 selfCell = ivec2(floor(gridPos));

  vec4 selfOpt = fetchSlopedOpticalAt(gridPos);
  bool inSolid = selfOpt.a >= 0.70;
  vec2 surfNormal = inSolid ? estimateSurfaceNormal(selfCell) : vec2(0.0, 1.0);

  vec3 staticDirect = vec3(0.0);
  int count = min(staticLightCount, 192);
  bool simplifiedStatic = (ptSimplifiedStaticLighting != 0);

  for (int i = 0; i < count; ++i) {
    WorldLight l = fetchStaticLight(i);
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

    vec3 trans;
    if (!simplifiedStatic && ptSoftShadowScale > 0.05 && dist > 0.45) {
      vec2 lightDir = toLight / max(dist, 1e-4);
      vec2 perpDir = vec2(-lightDir.y, lightDir.x);
      float penRad = min(l.emitterRadius * 0.55 * ptSoftShadowScale, dist * 0.35);
      vec3 tA = traceSpectralTransmittance(gridPos, targetPos + perpDir * penRad, ptSpectralDispersion, ptPenetrationScale, 36);
      vec3 tB = traceSpectralTransmittance(gridPos, targetPos - perpDir * penRad, ptSpectralDispersion, ptPenetrationScale, 36);
      trans = 0.5 * (tA + tB);
    } else {
      trans = traceSpectralTransmittance(gridPos, targetPos, ptSpectralDispersion, ptPenetrationScale, simplifiedStatic ? 28 : 36);
    }

    float ndl = 1.0;
    if (inSolid && dist > 0.05) {
      vec2 lightDir = toLight / dist;
      ndl = mix(0.80, 1.12, clamp(dot(surfNormal, lightDir) * 0.5 + 0.5, 0.0, 1.0));
    }

    staticDirect += l.color * (atten * ndl) * trans;
  }

  outColor = vec4(clamp(staticDirect, vec3(0.0), vec3(12.0)), 1.0);
}
