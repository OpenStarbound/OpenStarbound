#include "StarWorldPainter.hpp"
#include "StarAnimation.hpp"
#include "StarRoot.hpp"
#include "StarConfiguration.hpp"
#include "StarAssets.hpp"
#include "StarJsonExtra.hpp"

namespace Star {

WorldPainter::WorldPainter() {
  m_assets = Root::singleton().assets();

  m_camera.setScreenSize({800, 600});
  m_camera.setCenterWorldPosition(Vec2F());
  m_camera.setPixelRatio(Root::singleton().configuration()->get("zoomLevel").toFloat());

  m_highlightConfig = m_assets->json("/highlights.config");
  for (auto p : m_highlightConfig.get("highlightDirectives").iterateObject())
    m_highlightDirectives.set(EntityHighlightEffectTypeNames.getLeft(p.first), {p.second.getString("underlay", ""), p.second.getString("overlay", "")});

  m_entityBarOffset = jsonToVec2F(m_assets->json("/rendering.config:entityBarOffset"));
  m_entityBarSpacing = jsonToVec2F(m_assets->json("/rendering.config:entityBarSpacing"));
  m_entityBarSize = jsonToVec2F(m_assets->json("/rendering.config:entityBarSize"));
  m_entityBarIconOffset = jsonToVec2F(m_assets->json("/rendering.config:entityBarIconOffset"));
  m_preloadTextureChance = m_assets->json("/rendering.config:preloadTextureChance").toFloat();
}

void WorldPainter::renderInit(RendererPtr renderer) {
  m_assets = Root::singleton().assets();

  m_renderer = std::move(renderer);
  auto textureGroup = m_renderer->createTextureGroup(TextureGroupSize::Large);
  m_textPainter = make_shared<TextPainter>(m_renderer, textureGroup);
  m_tilePainter = make_shared<TilePainter>(m_renderer);
  m_drawablePainter = make_shared<DrawablePainter>(m_renderer, make_shared<AssetTextureGroup>(textureGroup));
  m_environmentPainter = make_shared<EnvironmentPainter>(m_renderer);
}

void WorldPainter::setCameraPosition(WorldGeometry const& geometry, Vec2F const& position) {
  m_camera.setWorldGeometry(geometry);
  m_camera.setCenterWorldPosition(position);
}

WorldCamera& WorldPainter::camera() {
  return m_camera;
}

void WorldPainter::update(float dt) {
  m_environmentPainter->update(dt);
}

void WorldPainter::render(WorldRenderData& renderData, function<bool()> lightWaiter, function<void(RenderStage)> stageCallback) {
  m_camera.setScreenSize(m_renderer->screenSize());
  m_camera.setTargetPixelRatio(Root::singleton().configuration()->get("zoomLevel").toFloat());

  m_assets = Root::singleton().assets();
  auto configuration = Root::singleton().configuration();
  bool fancyLighting = configuration->get("pathTracedLighting").optBool().value(true);
  bool monochromeLighting = configuration->get("monochromeLighting").optBool().value(false);

  // Sync built-in world-space uniforms and world data textures for all shaders
  RectF worldScreen = m_camera.worldScreenRect();
  Vec2F worldScreenMin = worldScreen.min();
  Vec2F worldScreenSize = worldScreen.size();
  Vec2F worldSize = Vec2F(renderData.geometry.size());
  Vec2F cameraPos = m_camera.centerWorldPosition();

  Vec2F cameraDelta = m_hasPreviousShaderFrame
      ? renderData.geometry.diff(cameraPos, m_previousShaderCameraPos)
      : Vec2F(0.0f, 0.0f);
  Vec2F prevWorldScreenSize = m_hasPreviousShaderFrame ? m_prevWorldScreenSize : worldScreenSize;
  Vec2F prevWorldScreenMin = cameraPos - cameraDelta - prevWorldScreenSize * 0.5f;

  auto const& sd = renderData.shaderData;
  Vec2F tileGridOriginDelta = (m_hasPreviousShaderFrame && sd.valid)
      ? Vec2F(
            (float)renderData.geometry.diff(sd.tileGridOrigin[0], m_prevTileGridOrigin[0]),
            (float)(sd.tileGridOrigin[1] - m_prevTileGridOrigin[1]))
      : Vec2F(0.0f, 0.0f);

  m_renderer->setGlobalEffectParameter("cameraWorldPosition", cameraPos);
  m_renderer->setGlobalEffectParameter("cameraWorldDelta", cameraDelta);
  m_renderer->setGlobalEffectParameter("cameraPixelRatio", m_camera.pixelRatio());
  m_renderer->setGlobalEffectParameter("tilePixels", (float)TilePixels);
  m_renderer->setGlobalEffectParameter("worldScreenMin", worldScreenMin);
  m_renderer->setGlobalEffectParameter("worldScreenSize", worldScreenSize);
  m_renderer->setGlobalEffectParameter("prevWorldScreenMin", prevWorldScreenMin);
  m_renderer->setGlobalEffectParameter("prevWorldScreenSize", prevWorldScreenSize);
  m_renderer->setGlobalEffectParameter("worldSize", worldSize);
  m_renderer->setGlobalEffectParameter("frameIndex", m_shaderFrameIndex);
  m_renderer->setGlobalEffectParameter("fancyLightingEnabled", fancyLighting && !renderData.isFullbright && sd.valid);
  m_renderer->setGlobalEffectParameter("monochromeLighting", monochromeLighting);
  m_renderer->setGlobalEffectParameter("worldFullbright", renderData.isFullbright);
  m_renderer->setGlobalEffectParameter("renderLayer", 0);
  m_renderer->setGlobalEffectParameter("tileRenderLayer", 0);

  if (sd.valid) {
    m_renderer->setGlobalEffectParameter("worldTime", sd.worldTime);
    m_renderer->setGlobalEffectParameter("timeOfDay", sd.timeOfDay);
    m_renderer->setGlobalEffectParameter("dayCycle", sd.dayCycle);
    m_renderer->setGlobalEffectParameter("dayLevel", sd.dayLevel);
    m_renderer->setGlobalEffectParameter("skyAlpha", sd.skyAlpha);
    m_renderer->setGlobalEffectParameter("inSpace", sd.inSpace);
    m_renderer->setGlobalEffectParameter("undergroundLevel", sd.undergroundLevel);
    m_renderer->setGlobalEffectParameter("environmentLight", sd.environmentLight);
    m_renderer->setGlobalEffectParameter("sunDirection", sd.sunDirection);
    m_renderer->setGlobalEffectParameter("sunColor", sd.sunColor);
    m_renderer->setGlobalEffectParameter("tileGridOrigin", Vec2F(sd.tileGridOrigin));
    m_renderer->setGlobalEffectParameter("tileGridSize", Vec2F(sd.tileGridSize));
    m_renderer->setGlobalEffectParameter("tileGridOriginDelta", tileGridOriginDelta);
    m_renderer->setGlobalEffectParameter("lightCount", (int)sd.lightCount);
    m_renderer->setGlobalEffectParameter("lightGridSize", Vec2F(sd.lightGridSize));
    m_renderer->setGlobalEffectParameter("staticLightCount", (int)sd.staticLightCount);

    // Detect if any shader slider affecting static direct lighting changed on GPU
    bool staticDirty = sd.staticCacheDirty || !m_hasPreviousShaderFrame;
    {
      auto paramFloat = [&](char const* name, float def) -> float {
        if (auto p = m_renderer->getEffectScriptableParameter("pt_static", name)) {
          if (auto f = p->ptr<float>()) return *f;
          if (auto i = p->ptr<int>()) return (float)*i;
          if (auto b = p->ptr<bool>()) return *b ? 1.0f : 0.0f;
        }
        return def;
      };
      float sp[4] = {
          paramFloat("ptSpectralDispersion", 1.0f),
          paramFloat("ptPenetrationScale", 1.0f),
          paramFloat("ptSoftShadowScale", 1.0f),
          paramFloat("ptSimplifiedStaticLighting", 0.0f)
        };
      XXHash64 ph;
      ph.push((char const*)sp, sizeof(sp));
      uint64_t pd = ph.digest();
      if (!m_hasLastStaticParamsHash || pd != m_lastStaticParamsHash) {
        staticDirty = true;
        m_lastStaticParamsHash = pd;
        m_hasLastStaticParamsHash = true;
      }
    }
    m_renderer->setGlobalEffectParameter("staticCacheDirty", staticDirty);

    m_renderer->setTileGridSize(sd.tileGridSize);
    m_renderer->setTexture("worldTileOptical", sd.tileOptical);
    m_renderer->setTexture("worldTileAlbedo", sd.tileAlbedo);
    m_renderer->setTexture("worldTileBackground", sd.tileBackground);
    m_renderer->setTexture("worldTileEmission", sd.tileEmission);
    m_renderer->setTexture("worldTileShape", sd.tileShape);
    m_renderer->setGlobalEffectParameter("hasTilePreview", sd.hasTilePreview);
    if (sd.hasTilePreview)
      m_renderer->setTexture("worldTilePreview", sd.tilePreview);
    m_renderer->setTexture("worldLights", sd.lightData);
    m_renderer->setTexture("worldLightGrid", sd.lightGrid);
    if (sd.staticCacheDirty && !sd.staticLightData.empty())
      m_renderer->setTexture("worldStaticLights", sd.staticLightData);
  } else {
    m_renderer->setGlobalEffectParameter("hasTilePreview", false);
    m_renderer->setGlobalEffectParameter("staticCacheDirty", false);
  }

  // Run GPU world-space lighting stage (e.g. path-traced spectral GI) before drawing world geometry
  if (stageCallback && !renderData.isFullbright && sd.valid)
    stageCallback(RenderStage::Lighting);

  m_tilePainter->setup(m_camera, renderData);

  // Stars, Debris Fields, Sky, and Orbiters

  // Use a fixed pixel ratio for certain things.
  Vec2F screenSizeF = Vec2F(m_camera.screenSize());
  float pixelRatioBasis = screenSizeF[1] / 1080.0f;
  float starAndDebrisRatio = lerp(0.0625f, pixelRatioBasis * 2.0f, m_camera.pixelRatio());
  float orbiterAndPlanetRatio = lerp(0.125f, pixelRatioBasis * 3.0f, m_camera.pixelRatio());

  // Compute exact screen-space UV of Starbound's rendered Sun & primary Moon orbiters
  {
    Vec2F orbiterViewSize = screenSizeF / orbiterAndPlanetRatio;
    Vec2F sunScreenUv(0.5f, -1.0f);
    float sunVisible = 0.0f;
    auto const& sky = renderData.skyRenderData;
    if (sky.settings && (sky.type == SkyType::Atmospheric || sky.type == SkyType::Atmosphereless)) {
      float sunRadius = sky.settings.queryFloat("sun.radius", 200.0f);
      Vec2F sunPosView = Vec2F::withAngle(sky.orbitAngle, sunRadius) + orbiterViewSize * 0.5f;
      Vec2F sunPosScreen = sunPosView * orbiterAndPlanetRatio;
      sunScreenUv = Vec2F(
          sunPosScreen[0] / max(screenSizeF[0], 1.0f),
          sunPosScreen[1] / max(screenSizeF[1], 1.0f));
      float sunElev = sin(sky.orbitAngle);
      sunVisible = clamp((sunElev + 0.30f) / 0.40f, 0.0f, 1.0f);
    }

    Vec2F moonScreenUv(0.5f, -1.0f);
    float moonVisible = 0.0f;
    if (sky.settings && sky.type != SkyType::Orbital && sky.type != SkyType::Warp) {
      auto backOrbiters = sky.backOrbiters(orbiterViewSize);
      float bestScale = -1.0f;
      const Vec2F correctionOrigin = {320.0f, 180.0f};
      for (auto const& orb : backOrbiters) {
        if (orb.type != SkyOrbiterType::Moon)
          continue;
        Vec2F pos = (screenSizeF * 0.5f) + (orb.position - correctionOrigin) * orbiterAndPlanetRatio;
        Vec2F uv(pos[0] / max(screenSizeF[0], 1.0f), pos[1] / max(screenSizeF[1], 1.0f));
        if (uv[0] > -0.15f && uv[0] < 1.15f && uv[1] > -0.15f && uv[1] < 1.15f && orb.scale > bestScale) {
          bestScale = orb.scale;
          moonScreenUv = uv;
          moonVisible = 1.0f;
        }
      }
    }

    m_renderer->setGlobalEffectParameter("sunScreenUv", sunScreenUv);
    m_renderer->setGlobalEffectParameter("sunVisible", sunVisible);
    m_renderer->setGlobalEffectParameter("moonScreenUv", moonScreenUv);
    m_renderer->setGlobalEffectParameter("moonVisible", moonVisible);
  }

  m_environmentPainter->renderStars(starAndDebrisRatio, screenSizeF, renderData.skyRenderData);
  m_environmentPainter->renderDebrisFields(starAndDebrisRatio, screenSizeF, renderData.skyRenderData);
  if (renderData.skyRenderData.type != SkyType::Atmosphereless)
    m_environmentPainter->renderBackOrbiters(orbiterAndPlanetRatio, screenSizeF, renderData.skyRenderData);
  m_environmentPainter->renderPlanetHorizon(orbiterAndPlanetRatio, screenSizeF, renderData.skyRenderData);
  m_environmentPainter->renderSky(screenSizeF, renderData.skyRenderData);
  m_environmentPainter->renderFrontOrbiters(orbiterAndPlanetRatio, screenSizeF, renderData.skyRenderData);
  if (renderData.skyRenderData.type == SkyType::Atmosphereless)
    m_environmentPainter->renderBackOrbiters(orbiterAndPlanetRatio, screenSizeF, renderData.skyRenderData);

  m_renderer->flush();

  if (stageCallback)
    stageCallback(RenderStage::PreWorld);

  bool lightMapUpdated = (!fancyLighting && lightWaiter) ? lightWaiter() : false;

  m_renderer->setEffectParameter("lightMapEnabled", !renderData.isFullbright);
  if (renderData.isFullbright) {
    m_renderer->setTexture("lightMap", Image::filled(Vec2U(1, 1), { 255, 255, 255, 255 }, PixelFormat::RGB24));
    m_renderer->setEffectParameter("lightMapMultiplier", 1.0f);
  } else {
    if (!fancyLighting && lightMapUpdated) {
      adjustLighting(renderData);
      m_renderer->setTexture("lightMap", renderData.lightMap);
    }
    m_renderer->setEffectParameter("lightMapMultiplier", m_assets->json("/rendering.config:lightMapMultiplier").toFloat());
    m_renderer->setEffectParameter("lightMapScale", Vec2F::filled(TilePixels * m_camera.pixelRatio()));
    m_renderer->setEffectParameter("lightMapOffset", m_camera.worldToScreen(Vec2F(renderData.lightMinPosition)));
  }

  // Parallax layers
  m_renderer->setGlobalEffectParameter("renderLayer", 1);

  auto parallaxDelta = m_camera.worldGeometry().diff(m_camera.centerWorldPosition(), m_previousCameraCenter);
  if (parallaxDelta.magnitude() > 10)
    m_parallaxWorldPosition = m_camera.centerWorldPosition();
  else
    m_parallaxWorldPosition += parallaxDelta;
  m_previousCameraCenter = m_camera.centerWorldPosition();
  m_parallaxWorldPosition[1] = m_camera.centerWorldPosition()[1];

  if (!renderData.parallaxLayers.empty())
    m_environmentPainter->renderParallaxLayers(m_parallaxWorldPosition, m_camera, renderData.parallaxLayers, renderData.skyRenderData);

  m_renderer->flush();
  if (stageCallback)
    stageCallback(RenderStage::PostParallax);

  // Main world layers

  Map<EntityRenderLayer, List<pair<EntityHighlightEffect, List<Drawable>>>> entityDrawables;
  for (auto& ed : renderData.entityDrawables) {
    for (auto& p : ed.layers)
      entityDrawables[p.first].append({ed.highlightEffect, std::move(p.second)});
  }

  auto entityDrawableIterator = entityDrawables.begin();
  auto renderEntitiesUntil = [this, &entityDrawables, &entityDrawableIterator](Maybe<EntityRenderLayer> until) {
    while (true) {
      if (entityDrawableIterator == entityDrawables.end())
        break;
      if (until && entityDrawableIterator->first >= *until)
        break;
      for (auto& edl : entityDrawableIterator->second)
        drawEntityLayer(std::move(edl.second), edl.first);
      ++entityDrawableIterator;
    }

    m_renderer->flush();
  };

  m_renderer->setGlobalEffectParameter("renderLayer", 2);
  renderEntitiesUntil(RenderLayerBackgroundOverlay);
  drawDrawableSet(renderData.backgroundOverlays);
  renderEntitiesUntil(RenderLayerBackgroundTile);
  m_renderer->setGlobalEffectParameter("renderLayer", 3);
  m_renderer->setGlobalEffectParameter("tileRenderLayer", 1);
  m_tilePainter->renderBackground(m_camera);
  m_renderer->setGlobalEffectParameter("tileRenderLayer", 0);
  if (stageCallback)
    stageCallback(RenderStage::PostBackground);

  m_renderer->setGlobalEffectParameter("renderLayer", 4);
  renderEntitiesUntil(RenderLayerPlatform);
  m_renderer->setGlobalEffectParameter("tileRenderLayer", 2);
  m_tilePainter->renderMidground(m_camera);
  m_renderer->setGlobalEffectParameter("tileRenderLayer", 0);
  renderEntitiesUntil(RenderLayerBackParticle);
  renderParticles(renderData, Particle::Layer::Back);
  renderEntitiesUntil(RenderLayerLiquid);
  m_renderer->setGlobalEffectParameter("renderLayer", 5);
  m_tilePainter->renderLiquid(m_camera);
  if (stageCallback)
    stageCallback(RenderStage::PostLiquid);

  m_renderer->setGlobalEffectParameter("renderLayer", 6);
  renderEntitiesUntil(RenderLayerMiddleParticle);
  renderParticles(renderData, Particle::Layer::Middle);
  renderEntitiesUntil(RenderLayerForegroundTile);
  m_renderer->setGlobalEffectParameter("tileRenderLayer", 2);
  m_tilePainter->renderForeground(m_camera);
  m_renderer->setGlobalEffectParameter("tileRenderLayer", 0);
  m_renderer->setGlobalEffectParameter("renderLayer", 7);
  renderEntitiesUntil(RenderLayerForegroundOverlay);
  drawDrawableSet(renderData.foregroundOverlays);
  renderEntitiesUntil(RenderLayerFrontParticle);
  renderParticles(renderData, Particle::Layer::Front);
  if (stageCallback)
    stageCallback(RenderStage::PostForeground);

  m_renderer->setGlobalEffectParameter("renderLayer", 8);
  renderEntitiesUntil(RenderLayerOverlay);
  drawDrawableSet(renderData.nametags);
  renderBars(renderData);
  renderEntitiesUntil({});

  auto dimLevel = round(renderData.dimLevel * 255);
  if (dimLevel != 0)
    m_renderer->render(renderFlatRect(RectF::withSize({}, Vec2F(m_camera.screenSize())), Vec4B(renderData.dimColor, dimLevel), 0.0f));

  m_previousShaderCameraPos = cameraPos;
  m_prevWorldScreenSize = worldScreenSize;
  if (sd.valid)
    m_prevTileGridOrigin = sd.tileGridOrigin;
  m_hasPreviousShaderFrame = true;
  ++m_shaderFrameIndex;

  int64_t textureTimeout = m_assets->json("/rendering.config:textureTimeout").toInt();
  m_textPainter->cleanup(textureTimeout);
  m_drawablePainter->cleanup(textureTimeout);
  m_environmentPainter->cleanup(textureTimeout);
  m_tilePainter->cleanup();
}

void WorldPainter::adjustLighting(WorldRenderData& renderData) {
  m_tilePainter->adjustLighting(renderData);
}

void WorldPainter::renderParticles(WorldRenderData& renderData, Particle::Layer layer) {
  const int textParticleFontSize = m_assets->json("/rendering.config:textParticleFontSize").toInt();
  const RectF particleRenderWindow = RectF::withSize(Vec2F(), Vec2F(m_camera.screenSize())).padded(m_assets->json("/rendering.config:particleRenderWindowPadding").toInt());

  if (!renderData.particles)
    return;

  for (Particle const& particle : *renderData.particles) {
    if (layer != particle.layer)
      continue;

    Vec2F position = m_camera.worldToScreen(particle.position);

    if (!particleRenderWindow.contains(position))
      continue;

    Vec2F size = Vec2F::filled(particle.size * m_camera.pixelRatio());

    if (particle.type == Particle::Type::Ember) {
      m_renderer->immediatePrimitives().emplace_back(std::in_place_type_t<RenderQuad>(),
        RectF(position - size / 2, position + size / 2),
        particle.color.toRgba(),
        particle.fullbright ? 0.0f : 1.0f);

    } else if (particle.type == Particle::Type::Streak) {
      // Draw a rotated quad streaking in the direction the particle is coming from.
      // Sadly this looks awful.
      Vec2F dir = particle.velocity.normalized();
      Vec2F sideHalf = dir.rot90() * m_camera.pixelRatio() * particle.size / 2;
      float length = particle.length * m_camera.pixelRatio();
      Vec4B color = particle.color.toRgba();
      float lightMapMultiplier = particle.fullbright ? 0.0f : 1.0f;
      m_renderer->immediatePrimitives().emplace_back(std::in_place_type_t<RenderQuad>(),
        position - sideHalf,
        position + sideHalf,
        position - dir * length + sideHalf,
        position - dir * length - sideHalf,
        color, lightMapMultiplier);

    } else if (particle.type == Particle::Type::Textured || particle.type == Particle::Type::Animated) {
      Drawable drawable;
      if (particle.type == Particle::Type::Textured)
        drawable = Drawable::makeImage(particle.image, 1.0f / TilePixels, true, Vec2F(0, 0));
      else
        drawable = particle.animation->drawable(1.0f / TilePixels);

      if (particle.flip && particle.flippable)
        drawable.scale(Vec2F(-1, 1));
      if (drawable.isImage() && particle.type != Particle::Type::Animated)
        drawable.imagePart().addDirectivesGroup(particle.directives, true);
      drawable.fullbright = particle.fullbright;
      drawable.color = particle.color;
      drawable.rotate(particle.rotation);
      drawable.scale(particle.size);
      drawable.translate(particle.position);
      drawDrawable(std::move(drawable));

    } else if (particle.type == Particle::Type::Text) {
      Vec2F position = m_camera.worldToScreen(particle.position);
      int size = min(128.0f, round((float)textParticleFontSize * m_camera.pixelRatio() * particle.size));
      if (size > 0) {
        m_textPainter->setFontSize(size);
        m_textPainter->setFontColor(particle.color.toRgba());
        m_textPainter->setProcessingDirectives("");
        m_textPainter->setFont("");
        m_textPainter->renderText(particle.string, {position, HorizontalAnchor::HMidAnchor, VerticalAnchor::VMidAnchor});
      }
    }
  }

  m_renderer->flush();
}

void WorldPainter::renderBars(WorldRenderData& renderData) {
  auto offset = m_entityBarOffset;
  for (auto const& bar : renderData.overheadBars) {
    auto position = bar.entityPosition + offset;
    offset += m_entityBarSpacing;
    if (bar.icon) {
      auto iconDrawPosition = position - (m_entityBarSize / 2).round() + m_entityBarIconOffset;
      drawDrawable(Drawable::makeImage(*bar.icon, 1.0f / TilePixels, true, iconDrawPosition));
    }

    if (!bar.detailOnly) {
      auto fullBar = RectF({}, {m_entityBarSize.x() * bar.percentage, m_entityBarSize.y()});
      auto emptyBar = RectF({m_entityBarSize.x() * bar.percentage, 0.0f}, m_entityBarSize);
      auto fullColor = bar.color;
      auto emptyColor = Color::Black;

      drawDrawable(Drawable::makePoly(PolyF(emptyBar), emptyColor, position));
      drawDrawable(Drawable::makePoly(PolyF(fullBar), fullColor, position));
    }
  }

  m_renderer->flush();
}

void WorldPainter::drawEntityLayer(List<Drawable> drawables, EntityHighlightEffect highlightEffect) {
  highlightEffect.level *= m_highlightConfig.getFloat("maxHighlightLevel", 1.0);
  if (m_highlightDirectives.contains(highlightEffect.type) && highlightEffect.level > 0) {
    // first pass, draw underlay
    auto underlayDirectives = m_highlightDirectives[highlightEffect.type].first;
    if (!underlayDirectives.empty()) {
      for (auto& d : drawables) {
        if (d.isImage()) {
          auto underlayDrawable = Drawable(d);
          underlayDrawable.fullbright = true;
          underlayDrawable.color = Color::rgbaf(1, 1, 1, highlightEffect.level * d.color.alphaF());
          underlayDrawable.imagePart().addDirectives(underlayDirectives, true);
          drawDrawable(std::move(underlayDrawable));
        }
      }
    }

    // second pass, draw main drawables and overlays
    auto overlayDirectives = m_highlightDirectives[highlightEffect.type].second;
    for (auto& d : drawables) {
      drawDrawable(d);
      if (!overlayDirectives.empty() && d.isImage()) {
        auto overlayDrawable = Drawable(d);
        overlayDrawable.fullbright = true;
        overlayDrawable.color = Color::rgbaf(1, 1, 1, highlightEffect.level * d.color.alphaF());
        overlayDrawable.imagePart().addDirectives(overlayDirectives, true);
        drawDrawable(std::move(overlayDrawable));
      }
    }
  } else {
    for (auto& d : drawables)
      drawDrawable(std::move(d));
  }
}

void WorldPainter::drawDrawable(Drawable drawable) {
  drawable.position = m_camera.worldToScreen(drawable.position);
  drawable.scale(m_camera.pixelRatio() * TilePixels, drawable.position);

  if (drawable.isLine())
    drawable.linePart().width *= m_camera.pixelRatio();

  // draw the drawable if it's on screen
  // if it's not on screen, there's a random chance to pre-load
  // pre-load is not done on every tick because it's expensive to look up images with long paths
  if (RectF::withSize(Vec2F(), Vec2F(m_camera.screenSize())).intersects(drawable.boundBox(false)))
    m_drawablePainter->drawDrawable(drawable);
  else if (drawable.isImage() && Random::randf() < m_preloadTextureChance)
    m_assets->tryImage(drawable.imagePart().image);
}

void WorldPainter::drawDrawableSet(List<Drawable>& drawables) {
  for (Drawable& drawable : drawables)
    drawDrawable(std::move(drawable));

  m_renderer->flush();
}

}
