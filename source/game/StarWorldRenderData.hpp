#pragma once

#include "StarImage.hpp"
#include "StarWorldTiles.hpp"
#include "StarEntityRenderingTypes.hpp"
#include "StarSkyRenderData.hpp"
#include "StarParallax.hpp"
#include "StarParticle.hpp"
#include "StarWeatherTypes.hpp"
#include "StarEntity.hpp"
#include "StarThread.hpp"
#include "StarCellularLighting.hpp"

namespace Star {

struct EntityDrawables {
  EntityHighlightEffect highlightEffect;
  Map<EntityRenderLayer, List<Drawable>> layers;
};


struct WorldShaderData {
  Vec2I tileGridOrigin;
  Vec2U tileGridSize;
  Image tileOptical = Image(PixelFormat::RGBA_F);
  Image tileAlbedo = Image(PixelFormat::RGBA32);
  Image tileBackground = Image(PixelFormat::RGBA32);
  Image tileEmission = Image(PixelFormat::RGBA_F);
  Image tileShape = Image(PixelFormat::RGBA32);
  Image tilePreview = Image(PixelFormat::RGBA32);
  bool hasTilePreview = false;
  Image lightData = Image(PixelFormat::RGBA_F);
  uint32_t lightCount = 0;
  Image lightGrid = Image(PixelFormat::RGBA_F);
  Vec2U lightGridSize = Vec2U(1, 1);

  Image staticLightData = Image(PixelFormat::RGBA_F);
  uint32_t staticLightCount = 0;
  bool staticCacheDirty = true;

  float worldTime = 0.0f;
  float timeOfDay = 0.0f;
  float dayCycle = 1.0f;
  float dayLevel = 1.0f;
  float skyAlpha = 1.0f;
  bool inSpace = false;
  float undergroundLevel = 0.0f;
  Vec3F environmentLight;
  Vec2F sunDirection = Vec2F(0.0f, 1.0f);
  Vec3F sunColor;
  bool valid = false;
};

struct WorldRenderData {
  void clear();

  WorldGeometry geometry;

  Vec2I tileMinPosition;
  RenderTileArray tiles;
  Vec2I lightMinPosition;
  Lightmap lightMap;
  WorldShaderData shaderData;

  List<EntityDrawables> entityDrawables;
  List<Particle> const* particles;

  List<OverheadBar> overheadBars;
  List<Drawable> nametags;

  List<Drawable> backgroundOverlays;
  List<Drawable> foregroundOverlays;

  List<ParallaxLayer> parallaxLayers;

  SkyRenderData skyRenderData;

  bool isFullbright = false;
  float dimLevel = 0.0f;
  Vec3B dimColor;
};

inline void WorldRenderData::clear() {
  tiles.resize({0, 0}); // keep reserved

  entityDrawables.clear();
  particles = nullptr;
  overheadBars.clear();
  nametags.clear();
  backgroundOverlays.clear();
  foregroundOverlays.clear();
  parallaxLayers.clear();
}

}
