#version 140

uniform sampler2D texture0;
uniform sampler2D texture1;
uniform sampler2D texture2;
uniform sampler2D texture3;
uniform vec2 textureSize0;
uniform vec2 textureSize1;
uniform vec2 textureSize2;
uniform vec2 textureSize3;
uniform bool lightMapEnabled;
uniform vec2 lightMapSize;
uniform sampler2D lightMap;
uniform float lightMapMultiplier;

// World-space path-traced lighting & normal shading inputs
uniform sampler2D ptLightMap;
uniform vec2 ptLightMapSize;
uniform sampler2D worldTileShape;
uniform sampler2D worldTileOptical;
uniform sampler2D worldTileBackground;
uniform sampler2D worldTilePreview;
uniform bool hasTilePreview;
uniform int tileRenderLayer;
uniform vec2 tileGridOrigin;
uniform vec2 tileGridSize;
uniform vec2 worldSize;
uniform vec2 sunDirection;
uniform vec3 environmentLight;
uniform bool fancyLightingEnabled;
uniform bool monochromeLighting;
uniform float ptExposure;
uniform float ptHighlightCap;
uniform float ptNormalStrength;

in vec2 fragmentTextureCoordinate;
flat in int fragmentTextureIndex;
in vec4 fragmentColor;
in float fragmentLightMapMultiplier;
in vec2 fragmentLightMapCoordinate;
in vec2 fragmentScreenUv;
in vec2 fragmentWorldPosition;

out vec4 outColor;

vec4 sampleAtlas(vec2 uv) {
  if (fragmentTextureIndex == 3)
    return texture(texture3, uv);
  else if (fragmentTextureIndex == 2)
    return texture(texture2, uv);
  else if (fragmentTextureIndex == 1)
    return texture(texture1, uv);
  else
    return texture(texture0, uv);
}

vec2 activeTextureSize() {
  if (fragmentTextureIndex == 3)
    return textureSize3;
  else if (fragmentTextureIndex == 2)
    return textureSize2;
  else if (fragmentTextureIndex == 1)
    return textureSize1;
  else
    return textureSize0;
}

vec4 cubic(float v) {
  vec4 n = vec4(1.0, 2.0, 3.0, 4.0) - v;
  vec4 s = n * n * n;
  float x = s.x;
  float y = s.y - 4.0 * s.x;
  float z = s.z - 4.0 * s.y + 6.0 * s.x;
  float w = 6.0 - x - y - z;
  return vec4(x, y, z, w);
}

vec4 bicubicSample(sampler2D tex, vec2 texcoord, vec2 texscale) {
  texcoord = texcoord - vec2(0.5, 0.5);

  float fx = fract(texcoord.x);
  float fy = fract(texcoord.y);
  texcoord.x -= fx;
  texcoord.y -= fy;

  vec4 xcubic = cubic(fx);
  vec4 ycubic = cubic(fy);

  vec4 c = vec4(texcoord.x - 0.5, texcoord.x + 1.5, texcoord.y - 0.5, texcoord.y + 1.5);
  vec4 s = vec4(xcubic.x + xcubic.y, xcubic.z + xcubic.w, ycubic.x + ycubic.y, ycubic.z + ycubic.w);
  vec4 offset = c + vec4(xcubic.y, xcubic.w, ycubic.y, ycubic.w) / s;

  vec4 sample0 = texture(tex, vec2(offset.x, offset.z) * texscale);
  vec4 sample1 = texture(tex, vec2(offset.y, offset.z) * texscale);
  vec4 sample2 = texture(tex, vec2(offset.x, offset.w) * texscale);
  vec4 sample3 = texture(tex, vec2(offset.y, offset.w) * texscale);

  float sx = s.x / (s.x + s.y);
  float sy = s.z / (s.z + s.w);

  return mix(
    mix(sample3, sample2, sx),
    mix(sample1, sample0, sx), sy);
}

vec3 sampleClassicLight(vec2 coord, vec2 scale) {
  const float threshold = 1.0;
  vec3 rgb = bicubicSample(lightMap, coord, scale).rgb;
  vec3 lower = min(rgb, threshold);
  vec3 upper = max(rgb, threshold) - threshold;
  return lower + (upper / (vec3(1.0) + upper));
}

vec3 samplePathTracedLight(vec2 screenUv) {
  vec2 uv = clamp(screenUv, vec2(0.0), vec2(1.0));
  vec2 ptSize = max(ptLightMapSize, vec2(1.0));
  vec3 rgb = max(bicubicSample(ptLightMap, uv * ptSize, 1.0 / ptSize).rgb, vec3(0.0)) * max(ptExposure, 0.05);
  if (monochromeLighting) {
    float l = dot(rgb, vec3(0.299, 0.587, 0.114));
    rgb = vec3(l);
  }
  // Configurable C1-smooth Reinhard highlight soft-cap controlled by ptHighlightCap [0.50 .. 1.50]:
  // Default 0.85 keeps snow/daylight crisp without blowing out whites; lower for softer highs, higher for punchier HDR.
  float cap = clamp(ptHighlightCap, 0.45, 1.60);
  float t = clamp((cap - 0.50) / 1.00, 0.0, 1.0);
  float knee = mix(0.55, 1.12, t);
  float head = mix(0.14, 0.65, t);
  vec3 lower = min(rgb, vec3(knee));
  vec3 upper = max(rgb - vec3(knee), vec3(0.0));
  return lower + (head * upper) / (vec3(head) + upper);
}

float texLum(vec4 c, float centerH) {
  // Recessed bevel at transparent sprite borders prevents dark-halo artifacts
  return (c.a > 0.35) ? dot(c.rgb, vec3(0.299, 0.587, 0.114)) : (centerH - 0.12);
}

bool isTileCellOccupied(ivec2 c, ivec2 maxCell, int layer) {
  ivec2 cc = clamp(c, ivec2(0), maxCell);
  if (layer == 1)
    return texelFetch(worldTileBackground, cc, 0).a > 0.08;
  return texelFetch(worldTileOptical, cc, 0).a > 0.25;
}

// Compute per-pixel texture normal relief + material-aware specular glint using the world light gradient!
vec3 applyPerPixelNormalShading(vec4 centerTex, vec3 baseColor, vec3 lightRgb, vec2 screenUv) {
  float hC = dot(centerTex.rgb, vec3(0.299, 0.587, 0.114));
  // Skip normal relief on disabled strength, transparent fades, or pure-black shadow overlay tiles (tiles/shadows.png)
  if (ptNormalStrength <= 0.01 || centerTex.a < 0.35 || hC < 0.015)
    return baseColor * lightRgb;

  vec2 gd = fragmentWorldPosition - tileGridOrigin;
  if (worldSize.x > 1.0) {
    float halfW = worldSize.x * 0.5;
    if (gd.x > halfW) gd.x -= worldSize.x;
    else if (gd.x < -halfW) gd.x += worldSize.x;
  }
  ivec2 maxCell = max(ivec2(0), ivec2(tileGridSize + vec2(0.5)) - ivec2(1));
  ivec2 cell = clamp(ivec2(floor(gd)), ivec2(0), maxCell);
  vec4 shapeInfo = texelFetch(worldTileShape, cell, 0);
  float specHint = shapeInfo.b;

  vec2 invTexSize = 1.0 / max(activeTextureSize(), vec2(1.0));
  float hL, hR, hD, hU;
  bool connectedEdgeX = false;
  bool connectedEdgeY = false;

  if (tileRenderLayer > 0 && isTileCellOccupied(cell, maxCell, tileRenderLayer)) {
    // Connected-tile normal mapping: prevent 8x8 tile border texels (px = 0 or 7) from sampling
    // outside the tile's atlas UV rect into dark edge-border pieces or transparent padding.
    int rawConn = int(shapeInfo.a * 255.0 + 0.5);
    int conn = (tileRenderLayer == 1) ? ((rawConn >> 4) & 15) : (rawConn & 15);
    bool connL = (conn & 1) != 0;
    bool connR = (conn & 2) != 0;
    bool connD = (conn & 4) != 0;
    bool connU = (conn & 8) != 0;

    ivec2 px = clamp(ivec2(floor(fract(fragmentWorldPosition) * 8.0)), ivec2(0), ivec2(7));
    bool atL = (px.x == 0);
    bool atR = (px.x == 7);
    bool atD = (px.y == 0);
    bool atU = (px.y == 7);

    if (atL) {
      if (connL) {
        hL = hC;
        connectedEdgeX = true;
      } else {
        bool airL = !isTileCellOccupied(cell + ivec2(-1, 0), maxCell, tileRenderLayer);
        hL = hC - (airL ? 0.07 : 0.025);
      }
    } else {
      hL = texLum(sampleAtlas(fragmentTextureCoordinate + vec2(-invTexSize.x, 0.0)), hC);
    }

    if (atR) {
      if (connR) {
        hR = hC;
        connectedEdgeX = true;
      } else {
        bool airR = !isTileCellOccupied(cell + ivec2(1, 0), maxCell, tileRenderLayer);
        hR = hC - (airR ? 0.07 : 0.025);
      }
    } else {
      hR = texLum(sampleAtlas(fragmentTextureCoordinate + vec2(invTexSize.x, 0.0)), hC);
    }

    if (atD) {
      if (connD) {
        hD = hC;
        connectedEdgeY = true;
      } else {
        bool airD = !isTileCellOccupied(cell + ivec2(0, -1), maxCell, tileRenderLayer);
        hD = hC - (airD ? 0.07 : 0.025);
      }
    } else {
      hD = texLum(sampleAtlas(fragmentTextureCoordinate + vec2(0.0, -invTexSize.y)), hC);
    }

    if (atU) {
      if (connU) {
        hU = hC;
        connectedEdgeY = true;
      } else {
        bool airU = !isTileCellOccupied(cell + ivec2(0, 1), maxCell, tileRenderLayer);
        hU = hC - (airU ? 0.07 : 0.025);
      }
    } else {
      hU = texLum(sampleAtlas(fragmentTextureCoordinate + vec2(0.0, invTexSize.y)), hC);
    }
  } else {
    hL = texLum(sampleAtlas(fragmentTextureCoordinate + vec2(-invTexSize.x,  0.0)), hC);
    hR = texLum(sampleAtlas(fragmentTextureCoordinate + vec2( invTexSize.x,  0.0)), hC);
    hD = texLum(sampleAtlas(fragmentTextureCoordinate + vec2( 0.0, -invTexSize.y)), hC);
    hU = texLum(sampleAtlas(fragmentTextureCoordinate + vec2( 0.0,  invTexSize.y)), hC);
  }

  float gx = hL - hR;
  float gy = hD - hU;
  // Suppress subtle low-contrast 1px tiling seams across connected same-material blocks
  // while preserving bold intentional features like brick mortar and panel ribs.
  if (connectedEdgeX)
    gx *= smoothstep(0.035, 0.12, abs(gx));
  if (connectedEdgeY)
    gy *= smoothstep(0.035, 0.12, abs(gy));

  // Tangent-space normal derived from pixel-art heightfield
  float bumpScale = 2.6 * clamp(ptNormalStrength, 0.0, 2.0);
  vec3 N = normalize(vec3(gx * bumpScale, gy * bumpScale, 1.0));

  // Extract dominant 2D world light direction from local ptLightMap luminance gradient
  vec2 ptStep = 1.75 / max(ptLightMapSize, vec2(1.0));
  float lL = dot(texture(ptLightMap, clamp(screenUv + vec2(-ptStep.x,  0.0), vec2(0.0), vec2(1.0))).rgb, vec3(0.299, 0.587, 0.114));
  float lR = dot(texture(ptLightMap, clamp(screenUv + vec2( ptStep.x,  0.0), vec2(0.0), vec2(1.0))).rgb, vec3(0.299, 0.587, 0.114));
  float lD = dot(texture(ptLightMap, clamp(screenUv + vec2( 0.0, -ptStep.y), vec2(0.0), vec2(1.0))).rgb, vec3(0.299, 0.587, 0.114));
  float lU = dot(texture(ptLightMap, clamp(screenUv + vec2( 0.0,  ptStep.y), vec2(0.0), vec2(1.0))).rgb, vec3(0.299, 0.587, 0.114));

  vec2 grad = vec2(lR - lL, lU - lD);
  float gradMag = length(grad);
  // Blend with sunDirection when gradient is weak (e.g. bright open outdoor daylight)
  float envStrength = dot(environmentLight, vec3(0.299, 0.587, 0.114));
  vec2 lightDir2D = grad * 14.0 + sunDirection * (0.35 * envStrength + 0.12);
  float dirLen = length(lightDir2D);
  vec2 normDir2D = (dirLen > 0.001) ? (lightDir2D / dirLen) : vec2(0.0, 1.0);
  float directionalConfidence = clamp(gradMag * 7.5 + envStrength * 0.55, 0.20, 1.0);

  vec3 L = normalize(vec3(normDir2D * 0.85, 0.72));
  float ndl = clamp(dot(N, L), 0.0, 1.0);

  // Diffuse micro-relief: brightens light-facing pixel bevels, subtly deepens opposite crevices
  float reliefAmount = clamp(0.45 * ptNormalStrength * directionalConfidence, 0.0, 0.75);
  float diffuseFactor = mix(1.0, 0.72 + 0.44 * ndl, reliefAmount);

  vec3 V = vec3(0.0, 0.0, 1.0);
  vec3 H = normalize(L + V);
  float spec = pow(max(dot(N, H), 0.0), 18.0);
  // Highlight edge/bevel pixels slightly more than flat uniform patches, gated by albedo/alpha so shadow quads stay matte
  float edgeDetail = clamp(length(vec2(gx, gy)) * 3.5, 0.0, 1.0);
  float specMask = smoothstep(0.03, 0.14, hC) * smoothstep(0.35, 0.85, centerTex.a);
  vec3 specular = lightRgb * (spec * specHint * edgeDetail * specMask * 0.34 * ptNormalStrength * directionalConfidence);
  specular = specular / (vec3(1.0) + specular * 1.6);

  return baseColor * lightRgb * diffuseFactor + specular;
}

void main() {
  vec4 texColor = sampleAtlas(fragmentTextureCoordinate);

  if (texColor.a <= 0.0)
    discard;

  vec4 finalColor = texColor * fragmentColor;
  float finalLightMapMultiplier = fragmentLightMapMultiplier * lightMapMultiplier;

  // Magic Starbound fullbright alpha (254 / 255)
  if (abs(texColor.a - 0.99607843137) < 0.002) {
    finalColor.a = fragmentColor.a;
    if (fancyLightingEnabled)
      finalColor.rgb *= 1.18;
  } else if (lightMapEnabled && finalLightMapMultiplier > 0.0) {
    if (fancyLightingEnabled) {
      vec3 lightRgb = samplePathTracedLight(fragmentScreenUv) * finalLightMapMultiplier;
      if (hasTilePreview) {
        vec2 gd = fragmentWorldPosition - tileGridOrigin;
        if (worldSize.x > 1.0) {
          float halfW = worldSize.x * 0.5;
          if (gd.x > halfW) gd.x -= worldSize.x;
          else if (gd.x < -halfW) gd.x += worldSize.x;
        }
        vec2 gSize = max(tileGridSize, vec2(1.0));
        if (gd.x >= -1.0 && gd.y >= -1.0 && gd.x <= gSize.x + 1.0 && gd.y <= gSize.y + 1.0) {
          vec4 prev = clamp(bicubicSample(worldTilePreview, gd, 1.0 / gSize), vec4(0.0), vec4(1.0));
          float w = smoothstep(0.02, 0.92, prev.a);
          if (w > 0.002) {
            // Un-premultiply RGB so the bicubic-feathered border glows cleanly in pure tint color
            vec3 prevCol = clamp(prev.rgb / max(prev.a, 0.08), vec3(0.0), vec3(1.0));
            vec3 target = max(lightRgb * 0.48 + prevCol * 0.78, prevCol * 0.88);
            lightRgb = mix(lightRgb, target, w);
          }
        }
      }
      finalColor.rgb = applyPerPixelNormalShading(texColor, finalColor.rgb, lightRgb, fragmentScreenUv);
    } else {
      finalColor.rgb *= sampleClassicLight(fragmentLightMapCoordinate, 1.0 / max(lightMapSize, vec2(1.0))) * finalLightMapMultiplier;
    }
  }
  outColor = finalColor;
}
