#include "StarWorldClient.hpp"
#include "StarAssets.hpp"
#include "StarIterator.hpp"
#include "StarLogging.hpp"
#include "StarBiome.hpp"
#include "StarMaterialRenderProfile.hpp"
#include "StarLiquidTypes.hpp"
#include "StarDamageDatabase.hpp"
#include "StarParticleDatabase.hpp"
#include "StarParticleManager.hpp"
#include "StarWorldImpl.hpp"
#include "StarPlayer.hpp"
#include "StarPlayerLog.hpp"
#include "StarAggressiveEntity.hpp"
#include "StarPhysicsEntity.hpp"
#include "StarItemDrop.hpp"
#include "StarItemDatabase.hpp"
#include "StarObjectDatabase.hpp"
#include "StarObject.hpp"
#include "StarEntityFactory.hpp"
#include "StarWorldTemplate.hpp"
#include "StarStoredFunctions.hpp"
#include "StarInspectableEntity.hpp"
#include "StarUniverseClient.hpp"
#include "StarCurve25519.hpp"

#include "StarUniverseClientLuaBindings.hpp"
#include "StarCelestialLuaBindings.hpp"

namespace Star {

const std::string SECRET_BROADCAST_PUBLIC_KEY = "SecretBroadcastPublicKey";
const std::string SECRET_BROADCAST_PREFIX = "\0Broadcast\0"s;

const float WorldClient::DropDist = 6.0f;
WorldClient::WorldClient(PlayerPtr mainPlayer, LuaRootPtr luaRoot, UniverseClient* universe) {
  // main client world, set up to render
  auto& root = Root::singleton();
  auto assets = root.assets();
  
  m_universe = universe;

  m_clientConfig = assets->json("/client.config");
  
  m_expiryTimer = GameTimer(0);
  
  m_headless = false;
  m_subWorldId = MainClientWorldId;

  m_currentStep = 0;
  m_currentTime = 0;
  m_fullBright = false;
  m_asyncLighting = false;
  m_worldDimTimer = GameTimer(m_clientConfig.getFloat("worldDimTime"));
  m_worldDimTimer.setDone();
  m_worldDimLevel = 0.0f;

  m_parallaxFadeTimer = GameTimer(m_clientConfig.getFloat("parallaxFadeTime"));
  m_parallaxFadeTimer.setDone();

  m_collisionDebug = false;
  m_inWorld = false;

  m_luaRoot = luaRoot;
  m_luaThreadCallbacks["universe"] = LuaBindings::makeUniverseClientThreadCallbacks(universe);
  m_luaThreadCallbacks["celestial"] = LuaBindings::makeCelestialCallbacks(universe->celestialDatabase());

  m_mainPlayer = mainPlayer;

  centerClientWindowOnPlayer(Vec2U(100, 100));

  m_collisionGenerator.init([this](int x, int y) {
    if (!m_predictedTiles.empty()) {
      if (auto p = m_predictedTiles.ptr({x, y})) {
        if (p->collision)
          return *p->collision;
      }
    }
    return m_tileArray->tile({x, y}).collision;
  });

  m_modifiedTilePredictionTimeout = (int)round(m_clientConfig.getFloat("modifiedTilePredictionTimeout") / GlobalTimestep);

  m_latency = 0.0;

  m_blockDamageParticle = Particle(m_clientConfig.getObject("blockDamageParticle"));
  m_blockDamageParticleVariance = Particle(m_clientConfig.getObject("blockDamageParticleVariance"));
  m_blockDamageParticleProbability = m_clientConfig.getFloat("blockDamageParticleProbability");

  m_blockDingParticle = Particle(m_clientConfig.getObject("blockDingParticle"));
  m_blockDingParticleVariance = Particle(m_clientConfig.getObject("blockDingParticleVariance"));
  m_blockDingParticleProbability = m_clientConfig.getFloat("blockDingParticleProbability");

  m_damageNotificationBatchDuration = m_clientConfig.getFloat("damageNotificationBatchDuration");

  m_ambientSounds.setTrackFadeInTime(assets->json("/interface.config:ambientTrackFadeInTime").toFloat());
  m_ambientSounds.setTrackSwitchGrace(assets->json("/interface.config:ambientTrackSwitchGrace").toFloat());

  m_musicTrack.setTrackSwitchGrace(assets->json("/interface.config:musicTrackSwitchGrace").toFloat());
  m_musicTrack.setTrackFadeInTime(assets->json("/interface.config:musicTrackFadeInTime").toFloat());

  m_altMusicTrack.setTrackFadeInTime(assets->json("/interface.config:musicTrackFadeInTime").toFloat());
  m_altMusicTrack.setTrackSwitchGrace(assets->json("/interface.config:musicTrackFadeInTime").toFloat());
  m_altMusicTrack.setVolume(0, 0, 0);
  m_altMusicActive = false;

  m_stopLightingThread = false;
  m_pendingLightReady = false;

  clearWorld();
}

WorldClient::WorldClient(ClientSubWorldId subWorldId, UniverseClient* universe) {
  // client subworld, doesn't render
  auto& root = Root::singleton();
  auto assets = root.assets();
  
  m_universe = universe;

  m_clientConfig = assets->json("/client.config");
  
  m_expiryTimer = GameTimer(m_clientConfig.getFloat("idleSubWorldExpireTime"));
  
  m_headless = true;

  m_currentStep = 0;
  m_currentTime = 0;

  m_inWorld = false;
  m_subWorldId = subWorldId;

  m_luaRoot = make_shared<LuaRoot>();
  m_luaRoot->luaEngine().setNullTerminated(false);
  m_luaRoot->tuneAutoGarbageCollection(m_clientConfig.getFloat("luaGcPause"), m_clientConfig.getFloat("luaGcStepMultiplier"));
  m_luaThreadCallbacks["universe"] = LuaBindings::makeUniverseClientThreadCallbacks(universe);
  m_luaThreadCallbacks["celestial"] = LuaBindings::makeCelestialCallbacks(universe->celestialDatabase());
  m_luaRoot->addCallbacks("universe",m_luaThreadCallbacks["universe"]);
  m_luaRoot->addCallbacks("celestial",m_luaThreadCallbacks["celestial"]);

  m_collisionGenerator.init([this](int x, int y) {
    if (!m_predictedTiles.empty()) {
      if (auto p = m_predictedTiles.ptr({x, y})) {
        if (p->collision)
          return *p->collision;
      }
    }
    return m_tileArray->tile({x, y}).collision;
  });

  m_modifiedTilePredictionTimeout = (int)round(m_clientConfig.getFloat("modifiedTilePredictionTimeout") / GlobalTimestep);

  m_latency = 0.0;

  m_damageNotificationBatchDuration = m_clientConfig.getFloat("damageNotificationBatchDuration");

  clearWorld();
}

WorldClient::~WorldClient() {
  if (m_lightingThread) {
    m_stopLightingThread = true;
    {
      MutexLocker locker(m_lightingMutex);
      m_lightingCond.broadcast();
    }

    m_lightingThread.finish();
  }
  clearWorld();
}

bool WorldClient::inWorld() const {
  return m_inWorld;
}

bool WorldClient::isHeadless() const {
  return m_headless;
}

ClientSubWorldId WorldClient::subWorldId() const {
  return m_subWorldId;
}

bool WorldClient::inSpace() const {
  if (!m_sky)
    return false;
  return m_sky->inSpace();
}

bool WorldClient::flying() const {
  if (!m_sky)
    return false;
  return m_sky->flying();
}

bool WorldClient::mainPlayerDead() const {
  if (inWorld() && !m_headless)
    return !m_entityMap->get<Player>(m_mainPlayer->entityId());
  else
    return false;
}

void WorldClient::reviveMainPlayer() {
  if (inWorld() && !m_headless && mainPlayerDead()) {
    m_mainPlayer->revive(m_playerStart);
    m_mainPlayer->init(this, m_entityMap->reserveEntityId(), EntityMode::Master);
    m_entityMap->addEntity(m_mainPlayer);
  }
}

bool WorldClient::respawnInWorld() const {
  return m_respawnInWorld;
}

void WorldClient::setRespawnInWorld(bool respawnInWorld) {
  m_respawnInWorld = respawnInWorld;
}

int64_t WorldClient::latency() const {
  return m_latency;
}

void WorldClient::resendEntity(EntityId entityId) {
  auto entity = m_entityMap->entity(entityId);
  if (!entity || !entity->isMaster() || !m_masterEntitiesNetVersion.contains(entity->entityId()))
    return;

  auto fromVersion = m_masterEntitiesNetVersion.take(entity->entityId());
  auto netRules = m_clientState.netCompatibilityRules();
  ByteArray finalNetState = entity->writeNetState(fromVersion, netRules).first;
  m_outgoingPackets.append(make_shared<EntityDestroyPacket>(entity->entityId(), std::move(finalNetState), false));
  notifyEntityCreate(entity);
}

void WorldClient::removeEntity(EntityId entityId, bool andDie) {
  auto entity = m_entityMap->entity(entityId);
  if (!entity)
    return;

  if (andDie) {
    ClientRenderCallback renderCallback;
    entity->destroy(&renderCallback);

    const List<Directives>* directives = nullptr;
    if (auto& worldTemplate = m_worldTemplate) {
      if (const auto& parameters = worldTemplate->worldParameters())
        if (auto& globalDirectives = m_worldTemplate->worldParameters()->globalDirectives)
          directives = &globalDirectives.get();
    }
    if (directives) {
      int directiveIndex = unsigned(entity->entityId()) % directives->size();
      for (auto& p : renderCallback.particles)
        p.directives.append(directives->get(directiveIndex));
    }

    m_particles->addParticles(std::move(renderCallback.particles));
    m_samples.appendAll(std::move(renderCallback.audios));
  }

  if (auto version = m_masterEntitiesNetVersion.maybeTake(entity->entityId())) {
    auto netRules = m_clientState.netCompatibilityRules();
    ByteArray finalNetState = entity->writeNetState(*version, netRules).first;
    m_outgoingPackets.append(make_shared<EntityDestroyPacket>(entity->entityId(), std::move(finalNetState), andDie));
  }

  m_entityMap->removeEntity(entityId);
  entity->uninit();
}

WorldTemplateConstPtr WorldClient::currentTemplate() const {
  return m_worldTemplate;
}

void WorldClient::setTemplate(Json newTemplate) {
  m_outgoingPackets.push_back(make_shared<UpdateWorldTemplatePacket>(newTemplate));
}

SkyConstPtr WorldClient::currentSky() const {
  return m_sky;
}

void WorldClient::timer(float delay, WorldAction worldAction) {
  if (!inWorld())
    return;

  m_timers.append({delay, worldAction});
}

EntityPtr WorldClient::closestEntity(Vec2F const& center, float radius, EntityFilter selector) const {
  if (!inWorld())
    return {};

  return m_entityMap->closestEntity(center, radius, selector);
}

void WorldClient::forAllEntities(EntityCallback callback) const {
  m_entityMap->forAllEntities(callback);
}

void WorldClient::forEachEntity(RectF const& boundBox, EntityCallback callback) const {
  if (!inWorld())
    return;
  m_entityMap->forEachEntity(boundBox, callback);
}

void WorldClient::forEachEntityLine(Vec2F const& begin, Vec2F const& end, EntityCallback callback) const {
  if (!inWorld())
    return;
  m_entityMap->forEachEntityLine(begin, end, callback);
}

void WorldClient::forEachEntityAtTile(Vec2I const& pos, EntityCallbackOf<TileEntity> callback) const {
  if (!inWorld())
    return;
  m_entityMap->forEachEntityAtTile(pos, callback);
}

EntityPtr WorldClient::findEntity(RectF const& boundBox, EntityFilter entityFilter) const {
  if (!inWorld())
    return {};
  return m_entityMap->findEntity(boundBox, entityFilter);
}

EntityPtr WorldClient::findEntityLine(Vec2F const& begin, Vec2F const& end, EntityFilter entityFilter) const {
  if (!inWorld())
    return {};
  return m_entityMap->findEntityLine(begin, end, entityFilter);
}

EntityPtr WorldClient::findEntityAtTile(Vec2I const& pos, EntityFilterOf<TileEntity> entityFilter) const {
  if (!inWorld())
    return {};
  return m_entityMap->findEntityAtTile(pos, entityFilter);
}

bool WorldClient::tileIsOccupied(Vec2I const& pos, TileLayer layer, bool includeEphemeral, bool checkCollision) const {
  if (!inWorld())
    return false;
  return WorldImpl::tileIsOccupied(m_tileArray, m_entityMap, pos, layer, includeEphemeral, checkCollision);
}

CollisionKind WorldClient::tileCollisionKind(Vec2I const& pos) const {
  if (!inWorld())
    return CollisionKind::Null;
  return WorldImpl::tileCollisionKind(m_tileArray, m_entityMap, pos);
}

void WorldClient::forEachCollisionBlock(RectI const& region, function<void(CollisionBlock const&)> const& iterator) const {
  if (!inWorld())
    return;

  const_cast<WorldClient*>(this)->freshenCollision(region);
  m_tileArray->tileEach(region, [iterator](Vec2I const& pos, ClientTile const& tile) {
      if (tile.getCollision() == CollisionKind::Null) {
        iterator(CollisionBlock::nullBlock(pos));
      } else {
        starAssert(!tile.collisionCacheDirty);
        for (auto const& block : tile.collisionCache)
          iterator(block);
      }
    });
}

bool WorldClient::isTileConnectable(Vec2I const& pos, TileLayer layer, bool tilesOnly) const {
  if (!inWorld())
    return false;

  return m_tileArray->tile(pos).isConnectable(layer, tilesOnly);
}

bool WorldClient::pointTileCollision(Vec2F const& point, CollisionSet const& collisionSet) const {
  if (!inWorld())
    return false;

  return m_tileArray->tile(Vec2I(point.floor())).isColliding(collisionSet);
}

bool WorldClient::lineTileCollision(Vec2F const& begin, Vec2F const& end, CollisionSet const& collisionSet) const {
  if (!inWorld())
    return false;

  return WorldImpl::lineTileCollision(m_geometry, m_tileArray, begin, end, collisionSet);
}

Maybe<pair<Vec2F, Vec2I>> WorldClient::lineTileCollisionPoint(Vec2F const& begin, Vec2F const& end, CollisionSet const& collisionSet) const {
  if (!inWorld())
    return {};

  return WorldImpl::lineTileCollisionPoint(m_geometry, m_tileArray, begin, end, collisionSet);
}

List<Vec2I> WorldClient::collidingTilesAlongLine(
    Vec2F const& begin, Vec2F const& end, CollisionSet const& collisionSet, int maxSize, bool includeEdges) const {
  if (!inWorld())
    return {};

  return WorldImpl::collidingTilesAlongLine(m_geometry, m_tileArray, begin, end, collisionSet, maxSize, includeEdges);
}

bool WorldClient::rectTileCollision(RectI const& region, CollisionSet const& collisionSet) const {
  if (!inWorld())
    return false;

  return WorldImpl::rectTileCollision(m_tileArray, region, collisionSet);
}

LiquidLevel WorldClient::liquidLevel(Vec2I const& pos) const {
  if (!inWorld())
    return {};
  return m_tileArray->tile(pos).liquid;
}

LiquidLevel WorldClient::liquidLevel(RectF const& region) const {
  if (!inWorld())
    return {};
  return WorldImpl::liquidLevel(m_tileArray, region);
}

TileModificationList WorldClient::validTileModifications(TileModificationList const& modificationList, bool allowEntityOverlap) const {
  if (!inWorld())
    return {};

  return WorldImpl::splitTileModifications(m_entityMap, modificationList, allowEntityOverlap, m_tileGetterFunction, [this](Vec2I pos, TileModification) {
      return !isTileProtected(pos);
    }).first;
}

TileModificationList WorldClient::applyTileModifications(TileModificationList const& modificationList, bool allowEntityOverlap) {
  if (!inWorld())
    return {};
  
  // thanks to new prediction: do each one by one so that previous modifications affect placeability
  
  TileModificationList success, failures, temp;
  TileModificationList const* list = &modificationList;

  while (true) {
    bool yay = false;
    for (size_t i = 0; i != list->size(); ++i) {
      auto& pair = list->at(i);
      if (!isTileProtected(pair.first)) {
        auto result = WorldImpl::validateTileModification(m_entityMap, pair.first, pair.second, allowEntityOverlap, m_tileGetterFunction);

        if (result.first) {
          informTilePrediction(pair.first, pair.second);
          success.append(pair);
          yay = true;
          continue;
        }
      }
      failures.append(pair);
    }
    if (yay) {
      list = &(temp = std::move(failures));
      failures = {};
      continue;
    }
    else break;
  }

  if (!success.empty())
    m_outgoingPackets.append(make_shared<ModifyTileListPacket>(std::move(success), true));

  return failures;
}

TileModificationList WorldClient::replaceTiles(TileModificationList const& modificationList, TileDamage const& tileDamage, bool applyDamage) {
  if (!inWorld())
    return {};
  
  // Tell client it can't send a replace packet
  auto netRules = m_clientState.netCompatibilityRules();
  if (netRules.isLegacy() || netRules.version() <= 3)
    return modificationList;
  
  TileModificationList success, failures;
  for (auto pair : modificationList) {
    if (!isTileProtected(pair.first) && WorldImpl::validateTileReplacement(pair.second))
      success.append(pair);
    else
      failures.append(pair);
  }

  m_outgoingPackets.append(make_shared<ReplaceTileListPacket>(std::move(success), tileDamage, applyDamage));

  return failures;
}

bool WorldClient::damageWouldDestroy(Vec2I const& pos, TileLayer layer, TileDamage const& tileDamage) const {
  if (!inWorld())
    return false;
  return WorldImpl::damageWouldDestroy(m_tileArray, pos, layer, tileDamage);
}

float WorldClient::gravity(Vec2F const& pos) const {
  if (!inWorld())
    return 0.0f;

  if (m_overrideGravity)
    return *m_overrideGravity;

  auto dungeonId = m_tileArray->tile(Vec2I::round(pos)).dungeonId;
  return m_dungeonIdGravity.maybe(dungeonId).value(currentTemplate()->gravity());
}

float WorldClient::windLevel(Vec2F const& pos) const {
  if (!inWorld())
    return 0.0f;

  auto layer = m_worldTemplate->weatherLayerAt(Vec2I::floor(pos));
  if (!layer || layer->domain != m_weatherDomain)
    return WorldImpl::windLevel(m_tileArray, pos, 0.0f);

  return WorldImpl::windLevel(m_tileArray, pos, m_weather.wind());
}

void WorldClient::setClientWindow(RectI window) {
  m_clientState.setWindow(window);
}

void WorldClient::centerClientWindowOnPlayer(Vec2U const& windowSize) {
  setClientWindow(RectI::withCenter(Vec2I::floor(m_mainPlayer->position()), Vec2I(windowSize)));
}

void WorldClient::centerClientWindowOnPlayer() {
  centerClientWindowOnPlayer(Vec2U(clientWindow().size()));
}

RectI WorldClient::clientWindow() const {
  return m_clientState.window();
}

WorldClientState& WorldClient::clientState() {
  return m_clientState;
}

void WorldClient::render(WorldRenderData& renderData, unsigned bufferTiles) {
  if (m_headless)
    return;
  
  if (!m_lightingThread && m_asyncLighting)
    m_lightingThread = Thread::invoke("WorldClient::lightingMain", mem_fn(&WorldClient::lightingMain), this);

  renderData.clear();
  if (!inWorld())
    return;

  // If we're dimming the world, then that takes priority
  m_worldDimTimer.tick();
  float dimRatio = m_worldDimTimer.percent();

  // Spends 80% of the time at pitch black with 10% ramp up and down

  m_worldDimColor = {}; // always reset this to prevent persistent dimming from other sources
  if (dimRatio) {
    if (dimRatio <= 0.1f)
      m_worldDimLevel = dimRatio / 0.1f;
    else if (dimRatio >= 0.9f)
      m_worldDimLevel = (1 - dimRatio) / (1 - 0.9f);
    else
      m_worldDimLevel = 1.0f;
  }

  List<LightSource> renderLightSources;
  List<bool> renderLightIsStatic;
  m_previewTiles.clear();

  renderData.geometry = m_geometry;

  ClientRenderCallback lightingRenderCallback;
  HashMap<EntityId, EntityLightStability> nextLightHistory;
  m_entityMap->forAllEntities([&](EntityPtr const& entity) {
    if (m_startupHiddenEntities.contains(entity->entityId()))
      return;

    size_t startIdx = lightingRenderCallback.lightSources.size();
    entity->renderLightSources(&lightingRenderCallback);
    size_t endIdx = lightingRenderCallback.lightSources.size();
    if (endIdx == startIdx)
      return;

    bool isStatic = false;
    if (entity->entityType() == EntityType::Object) {
      XXHash64 h;
      uint32_t cnt = (uint32_t)(endIdx - startIdx);
      h.push((char const*)&cnt, sizeof(cnt));
      for (size_t i = startIdx; i < endIdx; ++i) {
        auto const& ls = lightingRenderCallback.lightSources[i];
        bool isPt = (ls.type == LightType::Point);
        int32_t q[9] = {
            (int32_t)std::lround(ls.position[0] * 100.0f),
            (int32_t)std::lround(ls.position[1] * 100.0f),
            (int32_t)std::lround(ls.color[0] * 255.0f),
            (int32_t)std::lround(ls.color[1] * 255.0f),
            (int32_t)std::lround(ls.color[2] * 255.0f),
            (int32_t)(uint8_t)ls.type,
            isPt ? (int32_t)std::lround(ls.pointBeam * 100.0f) : 0,
            isPt ? (int32_t)std::lround(ls.beamAngle * 100.0f) : 0,
            isPt ? (int32_t)std::lround(ls.beamAmbience * 100.0f) : 100
          };
        h.push((char const*)q, sizeof(q));
      }
      uint64_t digest = h.digest();
      uint8_t stable = 0;
      if (auto prev = m_entityLightHistory.ptr(entity->entityId())) {
        if (prev->hash == digest)
          stable = min<uint8_t>(prev->stableFrames + 1, 10);
      }
      nextLightHistory[entity->entityId()] = EntityLightStability{digest, stable};
      isStatic = (stable >= 2);
    }

    for (size_t i = startIdx; i < endIdx; ++i)
      renderLightIsStatic.append(isStatic);
  });
  m_entityLightHistory = std::move(nextLightHistory);

  renderLightSources = std::move(lightingRenderCallback.lightSources);

  RectI window = m_clientState.window();
  RectI tileRange = window.padded(bufferTiles);
  renderData.tileMinPosition = tileRange.min();

  auto particleLightSources = m_particles->lightSources();
  bool fancyLighting = Root::singleton().configuration()->get("pathTracedLighting").optBool().value(true);

  // Extract world-space optical material grids and static/dynamic light buffers for the GPU shader engine
  {
    constexpr int ShaderGridPadding = 32;
    constexpr int GridSnap = 16;

    auto floorSnap = [](int v, int s) -> int {
      int r = v % s;
      return r < 0 ? (v - r - s) : (v - r);
    };
    auto ceilSnap = [](int v, int s) -> int {
      int r = v % s;
      return r == 0 ? v : (r > 0 ? (v + s - r) : (v - r));
    };

    RectI innerNeed = window.padded(ShaderGridPadding - 8);
    RectI paddedWin = window.padded(ShaderGridPadding);
    RectI snapTarget(
        floorSnap(paddedWin.xMin(), GridSnap),
        floorSnap(paddedWin.yMin(), GridSnap),
        ceilSnap(paddedWin.xMax(), GridSnap),
        ceilSnap(paddedWin.yMax(), GridSnap));

    bool reuseGrid = m_hasCachedShaderGrid
        && m_cachedShaderGridRect.xMin() <= innerNeed.xMin()
        && m_cachedShaderGridRect.xMax() >= innerNeed.xMax()
        && m_cachedShaderGridRect.yMin() <= innerNeed.yMin()
        && m_cachedShaderGridRect.yMax() >= innerNeed.yMax()
        && m_cachedShaderGridRect.width() <= snapTarget.width() + GridSnap * 2
        && m_cachedShaderGridRect.height() <= snapTarget.height() + GridSnap * 2;
    if (!reuseGrid) {
      m_cachedShaderGridRect = snapTarget;
      m_hasCachedShaderGrid = true;
    }

    RectI gridRect = m_cachedShaderGridRect;
    Vec2I gridOrigin = gridRect.min();
    unsigned gridW = (unsigned)max(1, gridRect.width());
    unsigned gridH = (unsigned)max(1, gridRect.height());

    auto& sd = renderData.shaderData;
    sd.tileGridOrigin = gridOrigin;
    sd.tileGridSize = Vec2U(gridW, gridH);
    if (sd.tileOptical.size() != sd.tileGridSize)
      sd.tileOptical.reset(sd.tileGridSize, PixelFormat::RGBA_F);
    if (sd.tileAlbedo.size() != sd.tileGridSize)
      sd.tileAlbedo.reset(sd.tileGridSize, PixelFormat::RGBA32);
    if (sd.tileBackground.size() != sd.tileGridSize)
      sd.tileBackground.reset(sd.tileGridSize, PixelFormat::RGBA32);
    if (sd.tileEmission.size() != sd.tileGridSize)
      sd.tileEmission.reset(sd.tileGridSize, PixelFormat::RGBA_F);
    if (sd.tileShape.size() != sd.tileGridSize)
      sd.tileShape.reset(sd.tileGridSize, PixelFormat::RGBA32);

    float* opticalData = (float*)sd.tileOptical.data();
    uint8_t* albedoData = sd.tileAlbedo.data();
    uint8_t* bgData = sd.tileBackground.data();
    float* emissionData = (float*)sd.tileEmission.data();
    uint8_t* shapeData = sd.tileShape.data();

    auto materialDatabase = Root::singleton().materialDatabase();
    auto liquidsDatabase = Root::singleton().liquidsDatabase();

    // Computes Starbound's slopedmaterialtemplate.config 8-bit corner cut mask for sloped tiles
    auto computeSlopeMask = [&](int wx, int wy, MaterialId selfMat, bool foreground) -> uint8_t {
      auto eq = [&](int dx, int dy) -> bool {
        auto const& nt = m_tileArray->tile(Vec2I(wx + dx, wy + dy));
        return (foreground ? nt.foreground : nt.background) == selfMat;
      };
      bool hasL  = eq(-1,  0), hasR  = eq( 1,  0), hasU  = eq( 0,  1), hasD  = eq( 0, -1);
      bool hasUL = eq(-1,  1), hasUR = eq( 1,  1), hasLL = eq(-1, -1), hasLR = eq( 1, -1);
      uint8_t mask = 0;
      if (!hasL && !hasU && !hasUL)
        mask |= (hasLL || hasUR) ? (1u << 0) : (1u << 4);
      if (!hasR && !hasU && !hasUR)
        mask |= (hasLR || hasUL) ? (1u << 1) : (1u << 5);
      if (!hasL && !hasD && !hasLL)
        mask |= (hasUL || hasLR) ? (1u << 2) : (1u << 6);
      if (!hasR && !hasD && !hasLR)
        mask |= (hasUR || hasLL) ? (1u << 3) : (1u << 7);
      return mask;
    };

    m_tileArray->tileEvalColumnsParallel(gridRect, [&](Vec2I const& pos, ClientTile const* column, size_t ySize) {
      int gx = pos[0] - gridOrigin[0];
      if (gx < 0 || gx >= (int)gridW)
        return;

      for (size_t y = 0; y < ySize; ++y) {
        int gy = pos[1] + (int)y - gridOrigin[1];
        if (gy < 0 || gy >= (int)gridH)
          continue;

        auto const& tile = column[y];
        size_t idx = ((size_t)gy * gridW + (size_t)gx) * 4;
        int wx = pos[0];
        int wy = pos[1] + (int)y;

        Vec3F fgAbs(0.0f, 0.0f, 0.0f);
        Vec3F fgAlbedo(0.0f, 0.0f, 0.0f);
        float optClass = 0.0f;
        float reflectivity = 0.0f;
        float specularity = 0.25f;
        uint8_t fgSlopeMask = 0;
        float liquidFill = (tile.liquid.liquid != EmptyLiquidId && tile.liquid.level > 0.02f)
            ? clamp(tile.liquid.level, 0.0f, 1.0f) : 0.0f;

        if (isRealMaterial(tile.foreground) || tile.foreground == StructureMaterialId) {
          auto const& prof = materialDatabase->materialOpticalProfile(tile.foreground);
          MaterialDatabase::resolveOpticalColors(prof, tile.foregroundHueShift, tile.foregroundColorVariant, fgAlbedo, fgAbs);
          optClass = prof.opticalClass;
          reflectivity = prof.reflectivity;
          specularity = prof.specularity;
          if (prof.isSloped)
            fgSlopeMask = computeSlopeMask(wx, wy, tile.foreground, true);
        } else if (!tile.foregroundLightTransparent) {
          // Closed doors and solid dynamic/object collision tiles (ObjectSolidMaterialId / CollisionKind::Dynamic)
          fgAbs = Vec3F(1.35f, 1.65f, 2.05f);
          fgAlbedo = Vec3F(0.46f, 0.37f, 0.28f);
          optClass = 0.90f;
          reflectivity = 0.55f;
          specularity = 0.40f;
        } else if (liquidFill > 0.0f) {
          if (auto liq = liquidsDatabase->liquidSettings(tile.liquid.liquid)) {
            fgAbs = liq->opticalAbsorption * (0.35f + 0.65f * liquidFill);
            fgAlbedo = Vec3F(liq->liquidColor[0] / 255.0f, liq->liquidColor[1] / 255.0f, liq->liquidColor[2] / 255.0f);
            optClass = 0.05f + 0.18f * liquidFill;
            reflectivity = liq->opticalScatter * liquidFill;
            specularity = 0.80f;
          }
        }

        opticalData[idx + 0] = fgAbs[0];
        opticalData[idx + 1] = fgAbs[1];
        opticalData[idx + 2] = fgAbs[2];
        opticalData[idx + 3] = optClass;

        albedoData[idx + 0] = (uint8_t)clamp<int>((int)(fgAlbedo[0] * 255.0f + 0.5f), 0, 255);
        albedoData[idx + 1] = (uint8_t)clamp<int>((int)(fgAlbedo[1] * 255.0f + 0.5f), 0, 255);
        albedoData[idx + 2] = (uint8_t)clamp<int>((int)(fgAlbedo[2] * 255.0f + 0.5f), 0, 255);
        albedoData[idx + 3] = (uint8_t)clamp<int>((int)(reflectivity * 255.0f + 0.5f), 0, 255);

        Vec3F bgAlbedo(0.0f, 0.0f, 0.0f);
        float bgOpacity = 0.0f;
        uint8_t bgSlopeMask = 0;
        if (isRealMaterial(tile.background) || tile.background == StructureMaterialId) {
          auto const& bgProf = materialDatabase->materialOpticalProfile(tile.background);
          Vec3F unusedBgAbs;
          MaterialDatabase::resolveOpticalColors(bgProf, tile.backgroundHueShift, tile.backgroundColorVariant, bgAlbedo, unusedBgAbs);
          if (tile.backgroundLightTransparent)
            bgOpacity = bgProf.chromaticTransmission ? 0.35f : 0.15f;
          else
            bgOpacity = 1.0f;
          if (bgProf.isSloped)
            bgSlopeMask = computeSlopeMask(wx, wy, tile.background, false);
          if (optClass <= 0.01f)
            specularity = bgProf.specularity;
        }

        bgData[idx + 0] = (uint8_t)clamp<int>((int)(bgAlbedo[0] * 255.0f + 0.5f), 0, 255);
        bgData[idx + 1] = (uint8_t)clamp<int>((int)(bgAlbedo[1] * 255.0f + 0.5f), 0, 255);
        bgData[idx + 2] = (uint8_t)clamp<int>((int)(bgAlbedo[2] * 255.0f + 0.5f), 0, 255);
        bgData[idx + 3] = (uint8_t)clamp<int>((int)(bgOpacity * 255.0f + 0.5f), 0, 255);

        // 4-way same-material connectivity mask for seamless connected-tile normal mapping:
        // bits 0..3 = foreground (L, R, D, U), bits 4..7 = background (L, R, D, U)
        uint8_t connMask = 0;
        if (isRealMaterial(tile.foreground) || tile.foreground == StructureMaterialId) {
          auto sameFg = [&](int dx, int dy) -> bool {
            auto const& nt = m_tileArray->tile(Vec2I(wx + dx, wy + dy));
            return nt.foreground == tile.foreground
                && nt.foregroundColorVariant == tile.foregroundColorVariant
                && nt.foregroundHueShift == tile.foregroundHueShift;
          };
          if (sameFg(-1,  0)) connMask |= (1u << 0);
          if (sameFg( 1,  0)) connMask |= (1u << 1);
          if (sameFg( 0, -1)) connMask |= (1u << 2);
          if (sameFg( 0,  1)) connMask |= (1u << 3);
        }
        if (isRealMaterial(tile.background) || tile.background == StructureMaterialId) {
          auto sameBg = [&](int dx, int dy) -> bool {
            auto const& nt = m_tileArray->tile(Vec2I(wx + dx, wy + dy));
            return nt.background == tile.background
                && nt.backgroundColorVariant == tile.backgroundColorVariant
                && nt.backgroundHueShift == tile.backgroundHueShift;
          };
          if (sameBg(-1,  0)) connMask |= (1u << 4);
          if (sameBg( 1,  0)) connMask |= (1u << 5);
          if (sameBg( 0, -1)) connMask |= (1u << 6);
          if (sameBg( 0,  1)) connMask |= (1u << 7);
        }

        shapeData[idx + 0] = fgSlopeMask;
        shapeData[idx + 1] = bgSlopeMask;
        shapeData[idx + 2] = (uint8_t)clamp<int>((int)(specularity * 255.0f + 0.5f), 0, 255);
        shapeData[idx + 3] = connMask;

        Vec3F emit(0.0f, 0.0f, 0.0f);
        if (tile.foreground != EmptyMaterialId || tile.foregroundMod != NoModId)
          emit += materialDatabase->radiantLight(tile.foreground, tile.foregroundMod);
        if (liquidFill > 0.0f)
          emit += liquidsDatabase->radiantLight(tile.liquid);
        if (tile.foregroundLightTransparent && (tile.background != EmptyMaterialId || tile.backgroundMod != NoModId))
          emit += materialDatabase->radiantLight(tile.background, tile.backgroundMod);

        emissionData[idx + 0] = emit[0];
        emissionData[idx + 1] = emit[1];
        emissionData[idx + 2] = emit[2];
        emissionData[idx + 3] = liquidFill;
      }
    });

    // Pack static (cached) and dynamic (per-frame) world light sources in grid-relative coordinates
    auto readBoolParam = [](String const& path, bool defVal) -> bool {
      auto cfg = Root::singleton().configuration()->getPath(path);
      if (!cfg.isNull()) {
        if (cfg.isType(Json::Type::Bool))
          return cfg.toBool();
        if (cfg.isType(Json::Type::Int) || cfg.isType(Json::Type::Float))
          return cfg.toFloat() > 0.5f;
      }
      return defVal;
    };
    bool simplifiedLighting = readBoolParam("postProcessGroups.fancyLighting.parameters.ptSimplifiedLighting", true);
    bool simplifiedStaticLighting = readBoolParam("postProcessGroups.fancyLighting.parameters.ptSimplifiedStaticLighting", false);

    struct PackedGpuLight {
      Vec2F gridPos;
      float radius;
      float flags;
      Vec3F color;
      float intensity;
      Vec2F beamDir;
      float pointBeam;
      float beamAmbience;
      float emitterRadius;
      Vec2F areaHalf;
      float priority;
    };

    Vec2F gridCenter((float)gridW * 0.5f, (float)gridH * 0.5f);
    List<PackedGpuLight> rawStaticLights;
    List<PackedGpuLight> rawLights;
    rawStaticLights.reserve(renderLightSources.size());
    rawLights.reserve(32);

    auto resolveGridPos = [&](Vec2F const& pos) -> Vec2F {
      float xFloor = floor(pos[0]);
      float xOffset = (float)m_geometry.pdiff((int)xFloor, gridOrigin[0]) + (pos[0] - xFloor);
      return Vec2F(xOffset, pos[1] - (float)gridOrigin[1]);
    };

    auto spillLightToEmission = [&](Vec2F const& gp, Vec3F const& col, float scale) {
      int gx = (int)floor(gp[0]);
      int gy = (int)floor(gp[1]);
      if (gx < 0 || gx >= (int)gridW || gy < 0 || gy >= (int)gridH)
        return;
      size_t idx = ((size_t)gy * gridW + (size_t)gx) * 4;
      Vec3F add = vmin(col * scale, Vec3F::filled(1.5f));
      emissionData[idx + 0] = min(emissionData[idx + 0] + add[0], 3.0f);
      emissionData[idx + 1] = min(emissionData[idx + 1] + add[1], 3.0f);
      emissionData[idx + 2] = min(emissionData[idx + 2] + add[2], 3.0f);
    };

    for (size_t li = 0; li < renderLightSources.size(); ++li) {
      auto const& light = renderLightSources[li];
      float maxI = max(light.color[0], max(light.color[1], light.color[2]));
      if (maxI <= 0.004f)
        continue;
      Vec2F gp = resolveGridPos(light.position);
      float baseRange = (light.type == LightType::Point) ? 38.0f
          : (light.type == LightType::PointAsSpread ? 34.0f : 30.0f);
      float radius = clamp(maxI * baseRange, 3.0f, 48.0f);
      if (gp[0] < -radius || gp[0] > (float)gridW + radius || gp[1] < -radius || gp[1] > (float)gridH + radius)
        continue;
      bool isPoint = (light.type == LightType::Point);
      float safePointBeam = (isPoint && std::isfinite(light.pointBeam)) ? max(0.0f, light.pointBeam) : 0.0f;
      float safeBeamAngle = (isPoint && std::isfinite(light.beamAngle)) ? light.beamAngle : 0.0f;
      float safeBeamAmbience = (isPoint && std::isfinite(light.beamAmbience)) ? clamp(light.beamAmbience, 0.0f, 1.0f) : 1.0f;
      Vec2F beamDir = Vec2F(1.0f, 0.0f).rotate(safeBeamAngle);
      float emitterRadius = (isPoint && safePointBeam > 0.25f) ? 0.22f
          : (isPoint ? 0.34f : 0.48f);
      float distSq = (gp - gridCenter).magnitudeSquared();
      float beamBoost = (safePointBeam > 0.25f) ? 2.5f : 1.0f;
      float priority = (maxI * radius * beamBoost) / (1.0f + distSq * 0.0025f);
      PackedGpuLight packed{
          gp, radius, (float)(uint8_t)light.type,
          light.color, maxI,
          beamDir, safePointBeam, safeBeamAmbience,
          emitterRadius, Vec2F(0.0f, 0.0f), priority
        };
      if (renderLightIsStatic[li])
        rawStaticLights.append(packed);
      else
        rawLights.append(packed);
    }

    auto coalesceAreaLights = [&](List<PackedGpuLight> const& input) -> List<PackedGpuLight> {
      List<PackedGpuLight> out;
      out.reserve(input.size() + 8);
      if (input.size() <= 1) {
        out = input;
        return out;
      }

      float mergeDist = (input.size() > 45) ? 2.85f : 2.15f;
      float mergeDistSq = mergeDist * mergeDist;
      constexpr float MaxClusterSpan = 10.0f;

      auto colorsSimilar95 = [](Vec3F const& a, float ia, Vec3F const& b, float ib) -> bool {
        float minI = min(ia, ib);
        float maxI = max(ia, ib);
        if (maxI <= 1e-4f || (minI / maxI) < 0.45f)
          return false;
        float lenA = a.magnitude();
        float lenB = b.magnitude();
        if (lenA <= 1e-4f || lenB <= 1e-4f)
          return false;
        float cosSim = (a * b) / (lenA * lenB);
        return cosSim >= 0.95f;
      };

      auto wallBetween = [&](Vec2F const& p1, Vec2F const& p2) -> bool {
        Vec2F mid = (p1 + p2) * 0.5f;
        int wx = m_geometry.xwrap(gridOrigin[0] + (int)floor(mid[0]));
        int wy = gridOrigin[1] + (int)floor(mid[1]);
        auto const& tile = m_tileArray->tile(Vec2I(wx, wy));
        return !tile.foregroundLightTransparent;
      };

      struct AreaCluster {
        Vec2F minPos;
        Vec2F maxPos;
        Vec2F lastPos;
        Vec3F sumColor;
        Vec3F refColor;
        float refIntensity;
        float maxRadius;
        float flags;
        float maxPriority;
        int count;
        List<Vec2F> memberPositions;
      };

      List<AreaCluster> clusters;
      clusters.reserve(input.size());

      for (auto const& l : input) {
        if (l.pointBeam > 0.10f) {
          out.append(l);
          continue;
        }

        bool merged = false;
        for (auto& c : clusters) {
          if (!colorsSimilar95(c.refColor, c.refIntensity, l.color, l.intensity))
            continue;

          Vec2F newMin = vmin(c.minPos, l.gridPos);
          Vec2F newMax = vmax(c.maxPos, l.gridPos);
          if ((newMax[0] - newMin[0]) > MaxClusterSpan || (newMax[1] - newMin[1]) > MaxClusterSpan)
            continue;

          bool nearMember = false;
          for (auto const& mp : c.memberPositions) {
            if ((l.gridPos - mp).magnitudeSquared() <= mergeDistSq && !wallBetween(mp, l.gridPos)) {
              nearMember = true;
              break;
            }
          }
          if (!nearMember)
            continue;

          c.minPos = newMin;
          c.maxPos = newMax;
          c.lastPos = l.gridPos;
          c.sumColor += l.color;
          c.maxRadius = max(c.maxRadius, l.radius);
          c.maxPriority = max(c.maxPriority, l.priority);
          c.count += 1;
          c.memberPositions.append(l.gridPos);
          merged = true;
          break;
        }

        if (!merged) {
          AreaCluster nc{l.gridPos, l.gridPos, l.gridPos, l.color, l.color, l.intensity, l.radius, l.flags, l.priority, 1, {l.gridPos}};
          clusters.append(std::move(nc));
        }
      }

      for (auto const& c : clusters) {
        Vec2F center = (c.minPos + c.maxPos) * 0.5f;
        Vec2F areaHalf = (c.maxPos - c.minPos) * 0.5f;
        Vec3F avgColor = c.sumColor / (float)c.count;
        float groupBoost = (c.count > 1) ? min(1.0f + 0.38f * log2f((float)c.count), 2.25f) : 1.0f;
        Vec3F finalColor = avgColor * groupBoost;
        float finalI = max(finalColor[0], max(finalColor[1], finalColor[2]));
        float maxHalf = max(areaHalf[0], areaHalf[1]);
        float radius = clamp(c.maxRadius + 0.45f * maxHalf, 6.0f, 48.0f);
        float emitterRadius = (c.count > 1)
            ? clamp(0.45f + 0.28f * maxHalf, 0.35f, 1.35f)
            : (c.flags == 1.0f ? 0.34f : 0.48f);
        float distSq = (center - gridCenter).magnitudeSquared();
        float priority = max(c.maxPriority, (finalI * radius) / (1.0f + distSq * 0.0025f)) * (1.0f + 0.08f * min(c.count, 8));
        out.append(PackedGpuLight{
            center, radius, c.flags,
            finalColor, finalI,
            Vec2F(1.0f, 0.0f), 0.0f, 1.0f,
            emitterRadius, areaHalf, priority
          });
      }
      return out;
    };

    // Pack static lights and hash world geometry + static lights to skip GPU static rebuild when unchanged
    List<PackedGpuLight> staticGpuLights = simplifiedStaticLighting
        ? coalesceAreaLights(rawStaticLights)
        : std::move(rawStaticLights);
    constexpr size_t MaxStaticGpuLights = 192;
    if (staticGpuLights.size() > MaxStaticGpuLights) {
      std::partial_sort(staticGpuLights.begin(), staticGpuLights.begin() + MaxStaticGpuLights, staticGpuLights.end(),
          [](PackedGpuLight const& a, PackedGpuLight const& b) { return a.priority > b.priority; });
      for (size_t i = MaxStaticGpuLights; i < staticGpuLights.size(); ++i)
        spillLightToEmission(staticGpuLights[i].gridPos, staticGpuLights[i].color, 0.55f);
      staticGpuLights.resize(MaxStaticGpuLights);
    }

    {
      XXHash64 sh;
      int32_t hdr[5] = {gridOrigin[0], gridOrigin[1], (int32_t)gridW, (int32_t)gridH, simplifiedStaticLighting ? 1 : 0};
      sh.push((char const*)hdr, sizeof(hdr));
      size_t tileCount = (size_t)gridW * (size_t)gridH;
      sh.push((char const*)opticalData, tileCount * 4 * sizeof(float));
      sh.push((char const*)shapeData, tileCount * 4);
      uint32_t sCount = (uint32_t)staticGpuLights.size();
      sh.push((char const*)&sCount, sizeof(sCount));
      for (auto const& l : staticGpuLights) {
        float vals[13] = {
            l.gridPos[0], l.gridPos[1], l.radius, l.flags,
            l.color[0], l.color[1], l.color[2],
            l.beamDir[0], l.beamDir[1], l.pointBeam, l.beamAmbience,
            l.areaHalf[0], l.areaHalf[1]
          };
        sh.push((char const*)vals, sizeof(vals));
      }
      uint64_t staticDigest = sh.digest();
      sd.staticCacheDirty = !m_hasStaticLightHash || (staticDigest != m_lastStaticLightHash);
      m_lastStaticLightHash = staticDigest;
      m_hasStaticLightHash = true;
    }

    sd.staticLightCount = (uint32_t)staticGpuLights.size();
    if (sd.staticCacheDirty) {
      unsigned staticTexH = max<unsigned>(1, (unsigned)staticGpuLights.size());
      if (sd.staticLightData.size() != Vec2U(4, staticTexH))
        sd.staticLightData.reset(Vec2U(4, staticTexH), PixelFormat::RGBA_F);
      float* sdata = (float*)sd.staticLightData.data();
      if (staticGpuLights.empty()) {
        std::fill(sdata, sdata + 16, 0.0f);
      } else {
        for (size_t i = 0; i < staticGpuLights.size(); ++i) {
          auto const& l = staticGpuLights[i];
          float* row = sdata + i * 16;
          row[0] = l.gridPos[0];     row[1] = l.gridPos[1];     row[2] = l.radius;        row[3] = l.flags;
          row[4] = l.color[0];       row[5] = l.color[1];       row[6] = l.color[2];      row[7] = l.intensity;
          row[8] = l.beamDir[0];     row[9] = l.beamDir[1];     row[10] = l.pointBeam;    row[11] = l.beamAmbience;
          row[12] = l.emitterRadius; row[13] = 1.0f;            row[14] = l.areaHalf[0];  row[15] = l.areaHalf[1];
        }
      }
    }

    List<PackedGpuLight> gpuLights = simplifiedLighting
        ? coalesceAreaLights(rawLights)
        : std::move(rawLights);

    // Cluster nearby particle/projectile lights so dense trails don't stack blinding additive energy or bloat GPU loops
    struct ParticleCluster {
      Vec2F posSum;
      Vec2F minPos;
      Vec2F maxPos;
      float weightSum;
      Vec3F maxColor;
      Vec3F sumColor;
      int count;
    };
    List<ParticleCluster> particleClusters;
    float pClusterDistSq = simplifiedLighting ? 4.0f : 2.25f;

    for (auto const& pl : particleLightSources) {
      float maxI = max(pl.second[0], max(pl.second[1], pl.second[2]));
      if (maxI <= 0.008f)
        continue;
      Vec2F gp = resolveGridPos(pl.first);
      if (gp[0] < -20.0f || gp[0] > (float)gridW + 20.0f || gp[1] < -20.0f || gp[1] > (float)gridH + 20.0f)
        continue;

      bool merged = false;
      for (auto& c : particleClusters) {
        Vec2F center = c.posSum / c.weightSum;
        if ((gp - center).magnitudeSquared() <= pClusterDistSq) {
          c.posSum += gp * maxI;
          c.minPos = vmin(c.minPos, gp);
          c.maxPos = vmax(c.maxPos, gp);
          c.weightSum += maxI;
          c.maxColor = vmax(c.maxColor, pl.second);
          c.sumColor += pl.second;
          ++c.count;
          merged = true;
          break;
        }
      }
      if (!merged) {
        particleClusters.append(ParticleCluster{gp * maxI, gp, gp, maxI, pl.second, pl.second, 1});
      }
    }

    for (auto const& c : particleClusters) {
      Vec2F gp = c.posSum / c.weightSum;
      Vec2F areaHalf = simplifiedLighting ? vmin((c.maxPos - c.minPos) * 0.5f, Vec2F::filled(2.5f)) : Vec2F(0.0f, 0.0f);
      // Soft logarithmic boost for multi-particle trails instead of raw additive explosion
      float extraBoost = 1.0f + 0.16f * logf((float)c.count);
      Vec3F col = c.maxColor * extraBoost;
      float maxI = max(col[0], max(col[1], col[2]));
      float radius = clamp(maxI * 15.0f, 3.0f, 20.0f);
      if (gp[0] < -radius || gp[0] > (float)gridW + radius || gp[1] < -radius || gp[1] > (float)gridH + radius)
        continue;
      float distSq = (gp - gridCenter).magnitudeSquared();
      float priority = (maxI * radius * 0.65f) / (1.0f + distSq * 0.003f);
      gpuLights.append(PackedGpuLight{
          gp, radius, 3.0f,
          col, maxI,
          Vec2F(1.0f, 0.0f), 0.0f, 1.0f,
          0.36f, areaHalf, priority
        });
    }

    constexpr size_t MaxActiveGpuLights = 128;
    if (gpuLights.size() > MaxActiveGpuLights) {
      std::partial_sort(gpuLights.begin(), gpuLights.begin() + MaxActiveGpuLights, gpuLights.end(),
          [](PackedGpuLight const& a, PackedGpuLight const& b) { return a.priority > b.priority; });
      if (simplifiedLighting && !gpuLights.empty()) {
        for (size_t i = MaxActiveGpuLights; i < gpuLights.size(); ++i)
          spillLightToEmission(gpuLights[i].gridPos, gpuLights[i].color, 0.55f);
      }
      gpuLights.resize(MaxActiveGpuLights);
    } else if (simplifiedLighting && gpuLights.size() > 1) {
      // Sort descending by priority so brightest lights populate cluster slots first, maximizing early rejects
      std::sort(gpuLights.begin(), gpuLights.end(),
          [](PackedGpuLight const& a, PackedGpuLight const& b) { return a.priority > b.priority; });
    }

    // Build 4x4-tile light cluster grid (top 16 lights per cluster: top 5 traced as sub-tile Hero lights in pt_trace,
    // slots 5..15 traced cheaply at tile-grid res into ptDirectFill MRT and composited in 1 bilinear fetch!).
    // Light-outer bbox iteration + L1-cached 1-byte optical grid + fast branchless math keeps CPU time < 0.4ms.
    if (simplifiedLighting && !gpuLights.empty()) {
      constexpr unsigned ClusterTiles = 4;
      constexpr int ClusterLights = 16;
      unsigned clusterW = max<unsigned>(1, (gridW + ClusterTiles - 1) / ClusterTiles);
      unsigned clusterH = max<unsigned>(1, (gridH + ClusterTiles - 1) / ClusterTiles);
      size_t numClusters = (size_t)clusterW * (size_t)clusterH;
      sd.lightGridSize = Vec2U(clusterW, clusterH);
      Vec2U lgTexSize(clusterW * 4, clusterH);
      if (sd.lightGrid.size() != lgTexSize)
        sd.lightGrid.reset(lgTexSize, PixelFormat::RGBA_F);
      float* lgData = (float*)sd.lightGrid.data();

      // Compact L1-cache-friendly per-tile grid:
      // bits 0..6 = pre-scaled minSigma * 0.50 in 1/32 units (0..127), bit 7 = solid opaque flag (>= 0.70)
      size_t totalTiles = (size_t)gridW * (size_t)gridH;
      List<uint8_t> compactOpt(totalTiles, 0);
      for (size_t t = 0; t < totalTiles; ++t) {
        size_t oidx = t * 4;
        float optClass = opticalData[oidx + 3];
        if (optClass > 0.01f) {
          float minSigma = min(opticalData[oidx + 0], min(opticalData[oidx + 1], opticalData[oidx + 2]));
          uint8_t q = (uint8_t)clamp<int>((int)(minSigma * 16.0f + 0.5f), 1, 127);
          if (optClass >= 0.70f)
            q |= 0x80u;
          compactOpt[t] = q;
        }
      }

      List<int> clusterRaw(numClusters * ClusterLights, -1);
      List<float> clusterScore(numClusters * ClusterLights, -1.0f);
      List<uint8_t> clusterCounts(numClusters, 0);
      List<bool> usedInHomeCluster(gpuLights.size(), false);

      // Fast rational approximation of exp(-x) for x >= 0 (no libm call; ~5 cycles)
      auto fastExpNeg = [](float x) -> float {
        float y = 1.0f + x * 0.125f;
        float y2 = y * y;
        float y4 = y2 * y2;
        return 1.0f / (y4 * y4);
      };

      // Fast 2-tile-stride Beer-Lambert transmittance probe using L1-resident compactOpt
      auto probeClusterTransmittance = [&](Vec2F const& fromPos, Vec2F const& toPos) -> float {
        float dx = toPos[0] - fromPos[0];
        float dy = toPos[1] - fromPos[1];
        float lenSq = dx * dx + dy * dy;
        if (lenSq < 0.5625f)
          return 1.0f;
        float len = sqrtf(lenSq);
        int steps = min(10, max(1, (int)(len * 0.5f + 0.5f)));
        float invSteps = 1.0f / (float)steps;
        float stepX = dx * invSteps;
        float stepY = dy * invSteps;
        float px = fromPos[0] + stepX * 0.5f;
        float py = fromPos[1] + stepY * 0.5f;
        float stepScale = (len * invSteps) * (1.0f / 32.0f);
        float optDepth = 0.0f;
        for (int s = 0; s < steps; ++s) {
          int ix = (int)floor(px);
          int iy = (int)floor(py);
          if ((unsigned)ix < gridW && (unsigned)iy < gridH) {
            uint8_t packedOpt = compactOpt[(size_t)iy * gridW + (size_t)ix];
            uint8_t q = packedOpt & 0x7Fu;
            if (q != 0) {
              float endScale = (s == 0 || s == steps - 1) ? 0.35f : 1.0f;
              optDepth += (float)q * stepScale * endScale;
              if (optDepth > 6.5f)
                return 0.0f;
            }
          }
          px += stepX;
          py += stepY;
        }
        return fastExpNeg(optDepth);
      };

      // Light-outer loop: only visit clusters actually overlapping each light's bounding box!
      for (size_t i = 0; i < gpuLights.size(); ++i) {
        auto const& l = gpuLights[i];
        float lMinX = l.gridPos[0] - l.areaHalf[0];
        float lMaxX = l.gridPos[0] + l.areaHalf[0];
        float lMinY = l.gridPos[1] - l.areaHalf[1];
        float lMaxY = l.gridPos[1] + l.areaHalf[1];
        float r = l.radius;
        float rSq = r * r;
        float invR = 1.0f / max(r, 0.001f);
        float beamBoost = (l.pointBeam > 0.25f) ? 2.5f : 1.0f;
        float particleScale = (l.flags > 2.5f) ? 0.65f : 1.0f;
        float baseWeight = l.intensity * beamBoost * particleScale;

        int minCx = max(0, (int)floor((lMinX - r) * 0.25f));
        int maxCx = min((int)clusterW - 1, (int)floor((lMaxX + r) * 0.25f));
        int minCy = max(0, (int)floor((lMinY - r) * 0.25f));
        int maxCy = min((int)clusterH - 1, (int)floor((lMaxY + r) * 0.25f));

        for (int cy = minCy; cy <= maxCy; ++cy) {
          float boxMinY = (float)(cy * (int)ClusterTiles);
          float boxMaxY = boxMinY + (float)ClusterTiles;
          float dy = max(0.0f, max(boxMinY - lMaxY, lMinY - boxMaxY));
          float dySq = dy * dy;
          if (dySq >= rSq)
            continue;

          size_t rowOff = (size_t)cy * clusterW;
          for (int cx = minCx; cx <= maxCx; ++cx) {
            float boxMinX = (float)(cx * (int)ClusterTiles);
            float boxMaxX = boxMinX + (float)ClusterTiles;
            float dx = max(0.0f, max(boxMinX - lMaxX, lMinX - boxMaxX));
            float distSq = dx * dx + dySq;
            if (distSq >= rSq)
              continue;

            size_t cIdx = rowOff + (size_t)cx;
            size_t rawBase = cIdx * ClusterLights;
            uint8_t cnt = clusterCounts[cIdx];

            // Fast branchless match for GPU pow(1 - d/r, 1.35) / (1 + 0.003 * d^2)
            float dist = sqrtf(distSq);
            float normR = max(0.0f, 1.0f - dist * invR);
            float falloff = (normR * (0.30f + 0.70f * sqrtf(normR))) / (1.0f + distSq * 0.003f);
            float baseScore = baseWeight * falloff;

            if (cnt == ClusterLights && baseScore <= clusterScore[rawBase + ClusterLights - 1])
              continue;

            Vec2F nearPt(
                clamp(l.gridPos[0], boxMinX + 0.5f, boxMaxX - 0.5f),
                clamp(l.gridPos[1], boxMinY + 0.5f, boxMaxY - 0.5f));
            Vec2F targetPt(
                clamp(nearPt[0], lMinX, lMaxX),
                clamp(nearPt[1], lMinY, lMaxY));

            float transW = probeClusterTransmittance(nearPt, targetPt);
            // Only probe facing-edge corners when the center probe was heavily attenuated (e.g. doorway lintel)
            if (transW < 0.35f) {
              if (dx >= dy) {
                transW = max(transW, probeClusterTransmittance(Vec2F(nearPt[0], boxMinY + 0.5f), targetPt));
                if (transW < 0.35f)
                  transW = max(transW, probeClusterTransmittance(Vec2F(nearPt[0], boxMaxY - 0.5f), targetPt));
              } else {
                transW = max(transW, probeClusterTransmittance(Vec2F(boxMinX + 0.5f, nearPt[1]), targetPt));
                if (transW < 0.35f)
                  transW = max(transW, probeClusterTransmittance(Vec2F(boxMaxX - 0.5f, nearPt[1]), targetPt));
              }
            }
            if (transW < 0.0015f)
              continue;

            float score = baseScore * transW;
            if (cnt < ClusterLights || score > clusterScore[rawBase + ClusterLights - 1]) {
              int pos = (cnt < ClusterLights) ? (int)(clusterCounts[cIdx]++) : (ClusterLights - 1);
              while (pos > 0 && score > clusterScore[rawBase + pos - 1]) {
                clusterScore[rawBase + pos] = clusterScore[rawBase + pos - 1];
                clusterRaw[rawBase + pos] = clusterRaw[rawBase + pos - 1];
                --pos;
              }
              clusterScore[rawBase + pos] = score;
              clusterRaw[rawBase + pos] = (int)i;
            }
          }
        }
      }

      // Mark home clusters so any light completely crowded out of its own 4x4 cell spills into tileEmission
      for (size_t i = 0; i < gpuLights.size(); ++i) {
        auto const& l = gpuLights[i];
        int hcx = clamp((int)floor(l.gridPos[0] * 0.25f), 0, (int)clusterW - 1);
        int hcy = clamp((int)floor(l.gridPos[1] * 0.25f), 0, (int)clusterH - 1);
        size_t hBase = ((size_t)hcy * clusterW + (size_t)hcx) * ClusterLights;
        for (int k = 0; k < ClusterLights; ++k) {
          int v = clusterRaw[hBase + k];
          if (v < 0)
            break;
          if (v == (int)i) {
            usedInHomeCluster[i] = true;
            break;
          }
        }
      }

      // Check whether a shared seam between cluster (cx, cy) and (ncx, ncy) actually has open air on both sides.
      // Solid floors/walls already block light naturally — fading across them would wrongly darken a lit room's floor/ceiling!
      auto isSolidTile = [&](int tx, int ty) -> bool {
        if ((unsigned)tx >= gridW || (unsigned)ty >= gridH)
          return true;
        return (compactOpt[(size_t)ty * gridW + (size_t)tx] & 0x80u) != 0;
      };

      auto seamHasOpenAir = [&](int cx, int cy, int ncx, int ncy) -> bool {
        if (ncx != cx && ncy == cy) {
          int ax = (ncx > cx) ? (cx * (int)ClusterTiles + (int)ClusterTiles - 1) : (cx * (int)ClusterTiles);
          int bx = (ncx > cx) ? (ax + 1) : (ax - 1);
          int y0 = cy * (int)ClusterTiles;
          for (int k = 0; k < (int)ClusterTiles; ++k) {
            if (!isSolidTile(ax, y0 + k) && !isSolidTile(bx, y0 + k))
              return true;
          }
          return false;
        }
        if (ncy != cy && ncx == cx) {
          int ay = (ncy > cy) ? (cy * (int)ClusterTiles + (int)ClusterTiles - 1) : (cy * (int)ClusterTiles);
          int by = (ncy > cy) ? (ay + 1) : (ay - 1);
          int x0 = cx * (int)ClusterTiles;
          for (int k = 0; k < (int)ClusterTiles; ++k) {
            if (!isSolidTile(x0 + k, ay) && !isSolidTile(x0 + k, by))
              return true;
          }
          return false;
        }
        int ax = (ncx > cx) ? (cx * (int)ClusterTiles + (int)ClusterTiles - 1) : (cx * (int)ClusterTiles);
        int ay = (ncy > cy) ? (cy * (int)ClusterTiles + (int)ClusterTiles - 1) : (cy * (int)ClusterTiles);
        int bx = (ncx > cx) ? (ax + 1) : (ax - 1);
        int by = (ncy > cy) ? (ay + 1) : (ay - 1);
        return !isSolidTile(ax, ay) && !isSolidTile(bx, by);
      };

      // Encode each cluster slot with an 8-bit neighbor-eviction mask (bits 8..15): ONLY set a miss bit when
      // the light actually overlaps an adjacent cluster across open air AND was crowded out of a full neighbor.
      auto lightEvictedFromNeighbor = [&](int cx, int cy, int ncx, int ncy, int targetIdx) -> bool {
        if ((unsigned)ncx >= clusterW || (unsigned)ncy >= clusterH)
          return false;
        size_t nIdx = (size_t)ncy * clusterW + (size_t)ncx;
        if (clusterCounts[nIdx] < ClusterLights)
          return false;

        auto const& l = gpuLights[targetIdx];
        float cMinX = (float)(cx * (int)ClusterTiles);
        float cMaxX = cMinX + (float)ClusterTiles;
        float cMinY = (float)(cy * (int)ClusterTiles);
        float cMaxY = cMinY + (float)ClusterTiles;
        if (l.gridPos[0] >= cMinX && l.gridPos[0] < cMaxX && l.gridPos[1] >= cMinY && l.gridPos[1] < cMaxY)
          return false;

        float nMinX = (float)(ncx * (int)ClusterTiles);
        float nMaxX = nMinX + (float)ClusterTiles;
        float nMinY = (float)(ncy * (int)ClusterTiles);
        float nMaxY = nMinY + (float)ClusterTiles;
        float dx = max(0.0f, max(nMinX - (l.gridPos[0] + l.areaHalf[0]), (l.gridPos[0] - l.areaHalf[0]) - nMaxX));
        float dy = max(0.0f, max(nMinY - (l.gridPos[1] + l.areaHalf[1]), (l.gridPos[1] - l.areaHalf[1]) - nMaxY));
        float effRad = l.radius * 0.94f;
        if (dx * dx + dy * dy >= effRad * effRad)
          return false;

        size_t nBase = nIdx * ClusterLights;
        for (int k = 0; k < ClusterLights; ++k) {
          if (clusterRaw[nBase + k] == targetIdx)
            return false;
        }
        return seamHasOpenAir(cx, cy, ncx, ncy);
      };

      for (unsigned cy = 0; cy < clusterH; ++cy) {
        for (unsigned cx = 0; cx < clusterW; ++cx) {
          size_t rawBase = ((size_t)cy * clusterW + (size_t)cx) * ClusterLights;
          size_t outBase = ((size_t)cy * (clusterW * 4) + (size_t)(cx * 4)) * 4;
          for (int k = 0; k < ClusterLights; ++k) {
            int idx = clusterRaw[rawBase + k];
            if (idx < 0) {
              lgData[outBase + k] = -1.0f;
              continue;
            }
            int miss = 0;
            if (lightEvictedFromNeighbor((int)cx, (int)cy, (int)cx - 1, (int)cy,     idx)) miss |= (1 << 0);
            if (lightEvictedFromNeighbor((int)cx, (int)cy, (int)cx + 1, (int)cy,     idx)) miss |= (1 << 1);
            if (lightEvictedFromNeighbor((int)cx, (int)cy, (int)cx,     (int)cy - 1, idx)) miss |= (1 << 2);
            if (lightEvictedFromNeighbor((int)cx, (int)cy, (int)cx,     (int)cy + 1, idx)) miss |= (1 << 3);
            if (lightEvictedFromNeighbor((int)cx, (int)cy, (int)cx - 1, (int)cy - 1, idx)) miss |= (1 << 4);
            if (lightEvictedFromNeighbor((int)cx, (int)cy, (int)cx + 1, (int)cy - 1, idx)) miss |= (1 << 5);
            if (lightEvictedFromNeighbor((int)cx, (int)cy, (int)cx - 1, (int)cy + 1, idx)) miss |= (1 << 6);
            if (lightEvictedFromNeighbor((int)cx, (int)cy, (int)cx + 1, (int)cy + 1, idx)) miss |= (1 << 7);
            lgData[outBase + k] = (float)(idx | (miss << 8));
          }
        }
      }

      // Any excess light crowded out of its own 8x8 cluster spills softly into tileEmission for zero-cost GI!
      for (size_t i = 0; i < gpuLights.size(); ++i) {
        if (!usedInHomeCluster[i])
          spillLightToEmission(gpuLights[i].gridPos, gpuLights[i].color, 0.55f);
      }
    } else {
      sd.lightGridSize = Vec2U(1, 1);
      if (sd.lightGrid.size() != Vec2U(4, 1))
        sd.lightGrid.reset(Vec2U(4, 1), PixelFormat::RGBA_F);
      float* lgData = (float*)sd.lightGrid.data();
      for (int k = 0; k < 16; ++k)
        lgData[k] = -1.0f;
    }

    sd.lightCount = (uint32_t)gpuLights.size();
    unsigned lightTexH = max<unsigned>(1, (unsigned)gpuLights.size());
    if (sd.lightData.size() != Vec2U(4, lightTexH))
      sd.lightData.reset(Vec2U(4, lightTexH), PixelFormat::RGBA_F);
    float* ldata = (float*)sd.lightData.data();
    if (gpuLights.empty()) {
      std::fill(ldata, ldata + 16, 0.0f);
    } else {
      for (size_t i = 0; i < gpuLights.size(); ++i) {
        auto const& l = gpuLights[i];
        float* row = ldata + i * 16;
        row[0] = l.gridPos[0];     row[1] = l.gridPos[1];     row[2] = l.radius;        row[3] = l.flags;
        row[4] = l.color[0];       row[5] = l.color[1];       row[6] = l.color[2];      row[7] = l.intensity;
        row[8] = l.beamDir[0];     row[9] = l.beamDir[1];     row[10] = l.pointBeam;    row[11] = l.beamAmbience;
        row[12] = l.emitterRadius; row[13] = 1.0f;            row[14] = l.areaHalf[0];  row[15] = l.areaHalf[1];
      }
    }

    // World environment & sun/moon lighting parameters
    sd.worldTime = (float)m_currentTime;
    sd.timeOfDay = m_sky->timeOfDay();
    sd.dayCycle = m_sky->dayCycle();
    sd.dayLevel = m_sky->dayLevel();
    sd.skyAlpha = m_sky->skyAlpha();
    sd.inSpace = m_sky->inSpace() || m_sky->type() == SkyType::Atmosphereless;
    sd.undergroundLevel = m_worldTemplate->undergroundLevel();
    sd.environmentLight = m_sky->environmentLight().toRgbF();

    float orbitAngle = m_sky->orbitAngle();
    float sunX = cos(orbitAngle);
    float sunSin = sin(orbitAngle);
    // Smooth, branchless 24-hour light direction tracking Starbound's real sun orbit:
    // Day (sunSin >= 0): right horizon (dawn) -> zenith (noon) -> left horizon (dusk)
    // Night (sunSin < 0): smoothly sweeps overhead as gentle moonlight with zero snaps or flicker
    Vec2F rawSunDir(sunX, 0.32f + 0.68f * fabs(sunSin));
    sd.sunDirection = rawSunDir.normalized();

    if (m_sky->inSpace() || m_sky->type() == SkyType::Atmosphereless) {
      sd.sunColor = sd.environmentLight * 0.85f;
    } else {
      float dayFactor = clamp(sd.dayLevel, 0.0f, 1.0f);
      float horizonWarmth = clamp(1.0f - fabs(sunSin) * 1.4f, 0.0f, 1.0f);
      Vec3F dayTint(1.04f, 1.01f, 0.97f);
      Vec3F sunsetTint(1.32f, 0.88f, 0.58f);
      Vec3F nightTint(0.76f, 0.86f, 1.14f);
      Vec3F baseTint = lerp(dayFactor, nightTint, dayTint);
      float twilightWeight = horizonWarmth * clamp(dayFactor * 2.2f, 0.0f, 1.0f);
      Vec3F finalTint = lerp(twilightWeight, baseTint, sunsetTint);
      sd.sunColor = sd.environmentLight.piecewiseMultiply(finalTint);
    }
    sd.valid = true;
  }

  if (!m_fullBright && !fancyLighting) {
    {
      MutexLocker m_prepLocker(m_lightMapPrepMutex);
      m_pendingLights = std::move(renderLightSources);
      m_pendingParticleLights = std::move(particleLightSources);
      m_pendingLightRange = window.padded(1);
      m_pendingLightReady = true;
    } //Kae: Padded by one to fix light spread issues at the edges of the frame.

    if (m_asyncLighting)
      m_lightingCond.signal();
    else
      lightingCalc();
  }

  float pulseAmount = Root::singleton().assets()->json("/highlights.config:interactivePulseAmount").toFloat();
  float pulseRate = Root::singleton().assets()->json("/highlights.config:interactivePulseRate").toFloat();
  float pulseLevel = 1 - pulseAmount * 0.5 * (sin(2 * Constants::pi * pulseRate * Time::monotonicMilliseconds() / 1000.0) + 1);

  bool inspecting = m_mainPlayer->inspecting();
  float inspectionFlickerMultiplier = Random::randf(1 - Root::singleton().assets()->json("/highlights.config:inspectionFlickerAmount").toFloat(), 1);

  EntityId playerAimInteractive = NullEntityId;
  if (Root::singleton().configuration()->get("interactiveHighlight").toBool()) {
    if (auto entity = m_mainPlayer->bestInteractionEntity(false))
      playerAimInteractive = entity->entityId();
  }

  const List<Directives>* directives = nullptr;
  if (auto& worldTemplate = m_worldTemplate) {
    if (const auto& parameters = worldTemplate->worldParameters())
      if (auto& globalDirectives = parameters->globalDirectives)
        directives = &globalDirectives.get();
  }
  m_entityMap->forAllEntities([&](EntityPtr const& entity) {
      if (m_startupHiddenEntities.contains(entity->entityId()))
        return;

      ClientRenderCallback renderCallback;

      try { entity->render(&renderCallback); }
      catch (StarException const& e) {
        if (entity->isMaster()) // this is YOUR problem!!
          throw e; 
        else { // this is THEIR problem!!
          auto issue = printException(e, true);
          auto hash = hashOf(issue);
          if (!m_entityExceptionsLogged.contains(hash))
            m_entityExceptionsLogged.insert(hash);
          else
            issue = e.what();

          Logger::error("WorldClient: Exception caught in {}::render ({}): {}", EntityTypeNames.getRight(entity->entityType()), entity->entityId(), issue);
          auto toolUser = as<ToolUserEntity>(entity);
          String image = toolUser ? strf("/rendering/sprites/error_{}.png", DirectionNames.getRight(toolUser->facingDirection())) : "/rendering/sprites/error.png";
          Color color = Color::rgbf(0.8f + (float)sin(m_currentTime * Constants::pi * 2.0) * 0.2f, 0.0f, 0.0f);
          auto drawable = Drawable::makeImage(image, 1.0f / TilePixels, true, entity->position(), color);
          drawable.fullbright = true;
          renderCallback.addDrawable(std::move(drawable), RenderLayerMiddleParticle);
        }
      }
      

      EntityDrawables ed;
      for (auto& p : renderCallback.drawables) {
        if (directives) {
          int directiveIndex = unsigned(entity->entityId()) % directives->size();
          for (auto& d : p.second) {
            if (d.isImage())
              d.imagePart().addDirectives(directives->at(directiveIndex), true);
          }
        }
        ed.layers[p.first] = std::move(p.second);
      }

      if (m_interactiveHighlightMode || (!inspecting && entity->entityId() == playerAimInteractive)) {
        if (auto interactive = as<InteractiveEntity>(entity)) {
          if (interactive->isInteractive()) {
            ed.highlightEffect.type = EntityHighlightEffectType::Interactive;
            ed.highlightEffect.level = pulseLevel;
          }
        }
      } else if (inspecting) {
        if (auto inspectable = as<InspectableEntity>(entity)) {
          ed.highlightEffect = m_mainPlayer->inspectionHighlight(inspectable);
          ed.highlightEffect.level *= inspectionFlickerMultiplier;
        }
      }
      renderData.entityDrawables.append(std::move(ed));

      if (directives) {
        int directiveIndex = unsigned(entity->entityId()) % directives->size();
        for (auto& p : renderCallback.particles)
          p.directives.append(directives->get(directiveIndex));
      }
      
      m_particles->addParticles(std::move(renderCallback.particles));
      m_samples.appendAll(std::move(renderCallback.audios));
      m_previewTiles.appendAll(std::move(renderCallback.previewTiles));
      renderData.overheadBars.appendAll(std::move(renderCallback.overheadBars));

    }, [](EntityPtr const& a, EntityPtr const& b) {
      return a->entityId() < b->entityId();
    });

  m_tileArray->tileEachTo(renderData.tiles, tileRange, [&](RenderTile& renderTile, Vec2I const&, ClientTile const& clientTile) {
      renderTile.foreground = clientTile.foreground;
      renderTile.foregroundMod = clientTile.foregroundMod;

      renderTile.background = clientTile.background;
      renderTile.backgroundMod = clientTile.backgroundMod;

      renderTile.foregroundHueShift = clientTile.foregroundHueShift;
      renderTile.foregroundModHueShift = clientTile.foregroundModHueShift;
      renderTile.foregroundColorVariant = clientTile.foregroundColorVariant;
      renderTile.foregroundDamageType = clientTile.foregroundDamage.damageType();
      renderTile.foregroundDamageLevel = floatToByte(clientTile.foregroundDamage.damageEffectPercentage());

      renderTile.backgroundHueShift = clientTile.backgroundHueShift;
      renderTile.backgroundModHueShift = clientTile.backgroundModHueShift;
      renderTile.backgroundColorVariant = clientTile.backgroundColorVariant;
      renderTile.backgroundDamageType = clientTile.backgroundDamage.damageType();
      renderTile.backgroundDamageLevel = floatToByte(clientTile.backgroundDamage.damageEffectPercentage());

      renderTile.liquidId = clientTile.liquid.liquid;
      renderTile.liquidLevel = floatToByte(clientTile.liquid.level);
    });

  for (auto& pair : m_predictedTiles) {
    Vec2I tileArrayPos(m_geometry.pdiff(pair.first[0], renderData.tileMinPosition[0]), pair.first[1] - renderData.tileMinPosition[1]);
    if (tileArrayPos[0] >= 0 && tileArrayPos[0] < (int)renderData.tiles.size(0) && tileArrayPos[1] >= 0 && tileArrayPos[1] < (int)renderData.tiles.size(1)) {
      RenderTile& renderTile = renderData.tiles(tileArrayPos[0], tileArrayPos[1]);
      PredictedTile& p = pair.second;
      if (p.liquid) {
        auto& liquid = *p.liquid;
        if (liquid.liquid == renderTile.liquidId) {
          uint8_t added = floatToByte(liquid.level, true);
          renderTile.liquidLevel = (renderTile.liquidLevel > 255 - added) ? 255 : renderTile.liquidLevel + added;
        }
        else {
          renderTile.liquidId = liquid.liquid;
          renderTile.liquidLevel = floatToByte(liquid.level, true);
        }
      }

      pair.second.apply(renderTile);
    }
  }

  for (auto const& previewTile : m_previewTiles) {
    Vec2I tileArrayPos(m_geometry.pdiff(previewTile.position[0], renderData.tileMinPosition[0]), previewTile.position[1] - renderData.tileMinPosition[1]);
    if (tileArrayPos[0] >= 0 && tileArrayPos[0] < (int)renderData.tiles.size(0) && tileArrayPos[1] >= 0 && tileArrayPos[1] < (int)renderData.tiles.size(1)) {
      RenderTile& renderTile = renderData.tiles(tileArrayPos[0], tileArrayPos[1]);

      auto material = previewTile.matId;
      auto hueShift = previewTile.hueShift;
      auto colorVariant = previewTile.colorVariant;
      if (previewTile.updateMatId) {
        if (previewTile.foreground) {
          renderTile.foreground = material;
          renderTile.foregroundHueShift = hueShift;
          renderTile.foregroundColorVariant = colorVariant;
        } else {
          renderTile.background = material;
          renderTile.backgroundHueShift = hueShift;
          renderTile.backgroundColorVariant = colorVariant;
        }
      }

      if (previewTile.liqId != EmptyLiquidId) {
        renderTile.liquidId = previewTile.liqId;
        renderTile.liquidLevel = 255;
      }
    }
  }

  // Populate GPU preview tile light highlights (Matter Manipulator mining area, Paint Tool, block placement)
  {
    auto& sd = renderData.shaderData;
    sd.hasTilePreview = false;
    if (sd.valid && !m_previewTiles.empty()) {
      bool anyPreviewLight = false;
      for (auto const& previewTile : m_previewTiles) {
        if (previewTile.updateLight) {
          anyPreviewLight = true;
          break;
        }
      }
      if (anyPreviewLight) {
        if (sd.tilePreview.size() != sd.tileGridSize)
          sd.tilePreview.reset(sd.tileGridSize, PixelFormat::RGBA32);
        uint8_t* pdata = sd.tilePreview.data();
        std::memset(pdata, 0, (size_t)sd.tileGridSize[0] * sd.tileGridSize[1] * 4);
        for (auto const& previewTile : m_previewTiles) {
          if (!previewTile.updateLight)
            continue;
          int gx = m_geometry.pdiff(previewTile.position[0], sd.tileGridOrigin[0]);
          int gy = previewTile.position[1] - sd.tileGridOrigin[1];
          if (gx >= 0 && gx < (int)sd.tileGridSize[0] && gy >= 0 && gy < (int)sd.tileGridSize[1]) {
            size_t idx = ((size_t)gy * sd.tileGridSize[0] + (size_t)gx) * 4;
            pdata[idx + 0] = previewTile.light[0];
            pdata[idx + 1] = previewTile.light[1];
            pdata[idx + 2] = previewTile.light[2];
            pdata[idx + 3] = 255;
            sd.hasTilePreview = true;
          }
        }
      }
    }
  }

  renderData.particles = &m_particles->particles();
  LogMap::set("client_render_particle_count", renderData.particles->size());

  renderData.skyRenderData = m_sky->renderData();

  auto environmentBiome = mainEnvironmentBiome();

  m_parallaxFadeTimer.tick();
  if (m_parallaxFadeTimer.ready() && m_nextParallax) {
    m_currentParallax = m_nextParallax;
    m_nextParallax.reset();
  }

  if (environmentBiome)
    setParallax(environmentBiome->parallax);

  if (m_currentParallax) {
    if (m_parallaxFadeTimer.ready()) {
      renderData.parallaxLayers.appendAll(m_currentParallax->layers());
    } else {
      for (auto layer : m_currentParallax->layers()) {
        layer.alpha = min(1.0f, m_parallaxFadeTimer.percent() * 2);
        renderData.parallaxLayers.append(layer);
      }
    }
  }

  if (m_nextParallax) {
    for (auto layer : m_nextParallax->layers()) {
      layer.alpha = min(1.0f, (1.0f - m_parallaxFadeTimer.percent()) * 2);
      renderData.parallaxLayers.append(layer);
    }
  }

  auto weatherParallaxAsset = currentWeatherDomain() == m_weatherDomain ? m_weather.weatherParallax() : Maybe<String>();
  if (weatherParallaxAsset != m_weatherParallaxAsset || environmentBiome != m_weatherParallaxBiome) {
    m_weatherParallaxAsset = weatherParallaxAsset;
    m_weatherParallaxBiome = environmentBiome;
    m_weatherParallax.reset();

    if (weatherParallaxAsset && Root::singleton().assets()->assetExists(*weatherParallaxAsset)) {
      if (environmentBiome && environmentBiome->parallax) {
        m_weatherParallax = environmentBiome->parallax->createOverlay(*weatherParallaxAsset);
      } else {
        float hueShift = environmentBiome ? environmentBiome->hueShift : 0.0f;
        Maybe<TreeVariant> treeVariant;
        if (environmentBiome)
          treeVariant = environmentBiome->surfacePlaceables.firstTreeType();

        m_weatherParallax = make_shared<Parallax>(*weatherParallaxAsset,
            m_worldTemplate->worldSeed(), m_worldTemplate->surfaceLevel(), hueShift, std::move(treeVariant));
      }
      m_weatherParallax->fadeToSkyColor(m_sky->mainSkyColor());
    }
  }

  if (m_weatherParallax) {
    for (auto layer : m_weatherParallax->layers()) {
      layer.alpha *= m_weather.weatherIntensity();
      renderData.parallaxLayers.append(std::move(layer));
    }
  }

  double parallaxEpoch = m_sky->epochTime();
  float parallaxWind = currentWeatherDomain() == m_weatherDomain ? m_weather.wind() : 0.0f;
  if (m_lastParallaxWindEpoch && parallaxEpoch >= *m_lastParallaxWindEpoch) {
    double elapsed = parallaxEpoch - *m_lastParallaxWindEpoch;
    m_parallaxWindDirectionTime += elapsed * (parallaxWind > 0.0f ? 1.0 : -1.0);
    m_parallaxWindMagnitudeTime += elapsed * std::abs(parallaxWind);
    m_parallaxSignedWindTime += elapsed * parallaxWind;
  }
  m_lastParallaxWindEpoch = parallaxEpoch;

  auto functionDatabase = Root::singleton().functionDatabase();
  for (auto& layer : renderData.parallaxLayers) {
    if (layer.followsWind || layer.windSpeedMultiplier) {
      double windTime;
      float horizontalSpeed = layer.speed[0];
      if (layer.followsWind) {
        // Parallax texture offsets move the image opposite the offset sign,
        // so negate the magnitude to make positive wind move imagery right.
        horizontalSpeed = -std::abs(horizontalSpeed);
        windTime = layer.windSpeedMultiplier
            ? m_parallaxSignedWindTime * *layer.windSpeedMultiplier
            : m_parallaxWindDirectionTime;
      } else {
        windTime = m_parallaxWindMagnitudeTime * *layer.windSpeedMultiplier;
      }

      layer.parallaxOffset[0] += horizontalSpeed * windTime / m_sky->dayLength();
      layer.speed[0] = 0.0f;
    }

    if (!layer.timeOfDayCorrelation.empty())
      layer.alpha *= clamp((float)functionDatabase->function(layer.timeOfDayCorrelation)->evaluate(m_sky->timeOfDay() / m_sky->dayLength()), 0.0f, 1.0f);
  }

  stableSort(renderData.parallaxLayers, [](ParallaxLayer const& a, ParallaxLayer const& b) {
      return tie(a.zLevel, a.verticalOrigin) > tie(b.zLevel, b.verticalOrigin);
    });

  auto overlayToDrawable = [](WorldStructure::Overlay const& overlay) -> Drawable {
    Drawable drawable = Drawable::makeImage(overlay.image, 1.0f / TilePixels, false, overlay.min);
    drawable.fullbright = overlay.fullbright;
    return drawable;
  };

  renderData.backgroundOverlays = m_centralStructure.backgroundOverlays().transformed(overlayToDrawable);
  renderData.foregroundOverlays = m_centralStructure.foregroundOverlays().transformed(overlayToDrawable);

  renderData.isFullbright = m_fullBright;
  renderData.dimLevel = m_worldDimLevel;
  renderData.dimColor = m_worldDimColor;
}

List<AudioInstancePtr> WorldClient::pullPendingAudio() {
  return take(m_samples);
}

List<AudioInstancePtr> WorldClient::pullPendingMusic() {
  return take(m_music);
}

void WorldClient::dimWorld() {
  m_worldDimTimer.reset();
}

bool WorldClient::interactiveHighlightMode() const {
  return m_interactiveHighlightMode;
}

void WorldClient::setInteractiveHighlightMode(bool enabled) {
  m_interactiveHighlightMode = enabled;
}

void WorldClient::setParallax(ParallaxPtr newParallax) {
  if (newParallax) {
    if (!m_currentParallax) {
      m_currentParallax = newParallax;
    } else if (m_parallaxFadeTimer.ready() && newParallax != m_currentParallax) {
      m_nextParallax = newParallax;
      m_parallaxFadeTimer.reset();
    } else if (m_nextParallax && newParallax == m_currentParallax) {
      m_currentParallax = m_nextParallax;
      m_nextParallax = newParallax;
      m_parallaxFadeTimer.invert();
    }
  }
}

void WorldClient::overrideGravity(float gravity) {
  m_overrideGravity = gravity;
}

void WorldClient::resetGravity() {
  m_overrideGravity = {};
}

bool WorldClient::fullBright() const {
  return m_fullBright;
}

void WorldClient::setFullBright(bool fullBright) {
  m_fullBright = fullBright;
}

bool WorldClient::asyncLighting() const {
  return m_asyncLighting;
}

void WorldClient::setAsyncLighting(bool asyncLighting) {
  m_asyncLighting = asyncLighting;
}

bool WorldClient::collisionDebug() const {
  return m_collisionDebug;
}

void WorldClient::setCollisionDebug(bool collisionDebug) {
  m_collisionDebug = collisionDebug;
}

void WorldClient::handleIncomingPackets(List<PacketPtr> const& packets) {
  auto& root = Root::singleton();
  auto materialDatabase = root.materialDatabase();
  auto itemDatabase = root.itemDatabase();
  auto entityFactory = root.entityFactory();

  for (auto const& packet : packets) {
    if (!inWorld() && !is<WorldStartPacket>(packet))
      Logger::error("WorldClient received packet type {} while not in world", PacketTypeNames.getRight(packet->type()));

    if (auto worldStartPacket = as<WorldStartPacket>(packet)) {
      initWorld(*worldStartPacket);

    } else if (auto worldStopPacket = as<WorldStopPacket>(packet)) {
      Logger::info("Client received world stop packet, leaving: {}", worldStopPacket->reason);
      clearWorld();

    } else if (auto entityCreate = as<EntityCreatePacket>(packet)) {
      if (m_entityMap->entity(entityCreate->entityId)) {
        Logger::error("WorldClient received entity create packet with duplicate entity id {}, deleting old entity.", entityCreate->entityId);
        removeEntity(entityCreate->entityId, false);
      }

      auto netRules = m_clientState.netCompatibilityRules();
      auto entity = entityFactory->netLoadEntity(entityCreate->entityType, entityCreate->storeData, netRules);
      entity->readNetState(entityCreate->firstNetState, 0.0f, netRules);
      entity->init(this, entityCreate->entityId, EntityMode::Slave);
      m_entityMap->addEntity(entity);

      if (m_interpolationTracker.interpolationEnabled()) {
        entity->enableInterpolation(m_interpolationTracker.extrapolationHint());

        // Delay appearance of new slaved entities to match with interplation
        // state.
        m_startupHiddenEntities.add(entityCreate->entityId);
        timer(m_interpolationTracker.interpolationLeadTime(), [this, entityId = entityCreate->entityId](World*) {
            m_startupHiddenEntities.remove(entityId);
          });
      }

    } else if (auto entityUpdateSet = as<EntityUpdateSetPacket>(packet)) {
      float interpolationLeadTime = m_interpolationTracker.interpolationLeadTime();
      m_entityMap->forAllEntities([&](EntityPtr const& entity) {
          EntityId entityId = entity->entityId();
          if (connectionForEntity(entityId) == entityUpdateSet->forConnection) {
            starAssert(entity->isSlave());
            entity->readNetState(entityUpdateSet->deltas.value(entityId), interpolationLeadTime, m_clientState.netCompatibilityRules());
          }
        });

    } else if (auto entityDestroy = as<EntityDestroyPacket>(packet)) {
      if (auto entity = m_entityMap->entity(entityDestroy->entityId)) {
        entity->readNetState(entityDestroy->finalNetState, m_interpolationTracker.interpolationLeadTime(), m_clientState.netCompatibilityRules());

        // Before destroying the entity, we should make sure that the entity is
        // using the absolute latest data, so we disable interpolation.

        if (m_interpolationTracker.interpolationEnabled() && entityDestroy->death) {
          // Delay death packets by the interpolation step to give time for
          // interpolation to catch up.
          timer(m_interpolationTracker.interpolationLeadTime(), [this, entity, entityDestroy](World*) {
              entity->disableInterpolation();
              removeEntity(entityDestroy->entityId, entityDestroy->death);
            });
        } else {
          entity->disableInterpolation();
          removeEntity(entityDestroy->entityId, entityDestroy->death);
        }
      }

    } else if (auto structurePacket = as<CentralStructureUpdatePacket>(packet)) {
      m_centralStructure = WorldStructure(structurePacket->structureData);

    } else if (auto tileArrayUpdate = as<TileArrayUpdatePacket>(packet)) {
      RectI tileRegion = RectI::withSize(tileArrayUpdate->min, Vec2I(tileArrayUpdate->array.size()));

      // NOTE: We're creating client side sectors on tileArrayUpdate here, and
      // at no other time, and this is sort of a big assumption that
      // tileArrayUpdate happens for all valid client side sectors first before
      // any other tile updates.
      for (auto const& sector : m_tileArray->validSectorsFor(tileRegion))
        m_tileArray->loadDefaultSector(sector);

      for (int x = tileRegion.xMin(); x < tileRegion.xMax(); ++x) {
        for (int y = tileRegion.yMin(); y < tileRegion.yMax(); ++y)
          readNetTile({x, y}, tileArrayUpdate->array(x - tileRegion.xMin(), y - tileRegion.yMin()), false);
      }
      dirtyCollision(tileRegion);

    } else if (auto tileUpdate = as<TileUpdatePacket>(packet)) {
      readNetTile(tileUpdate->position, tileUpdate->tile);

    } else if (auto tileDamageUpdate = as<TileDamageUpdatePacket>(packet)) {
      if (ClientTile* tile = m_tileArray->modifyTile(tileDamageUpdate->position)) {
        if (tileDamageUpdate->layer == TileLayer::Foreground)
          tile->foregroundDamage = tileDamageUpdate->tileDamage;
        else
          tile->backgroundDamage = tileDamageUpdate->tileDamage;

        m_damagedBlocks.add(tileDamageUpdate->position);
      }

    } else if (auto tileModificationFailure = as<TileModificationFailurePacket>(packet)) {
      // TODO: Right now we assume that every tile modification was caused by a
      // player, but this may not be true in the future.  In the future, there
      // may be context hints with tile modifications to figure out what to do
      // with failures.
      for (auto& modification : tileModificationFailure->modifications) {
        auto findPrediction = m_predictedTiles.find(modification.first);
        if (findPrediction != m_predictedTiles.end()) {
          auto& p = findPrediction->second;
          if (auto placeMaterial = modification.second.ptr<PlaceMaterial>()) {
            if (placeMaterial->layer == TileLayer::Foreground) {
              p.foreground.reset();
              p.foregroundHueShift.reset();
              if (p.collision) {
                p.collision.reset();
                dirtyCollision(RectI::withSize(modification.first, { 1, 1 }));
              }
            }
            else {
              p.background.reset();
              p.backgroundHueShift.reset();
            }
          } else if (auto placeMod = modification.second.ptr<PlaceMod>()) {
            if (placeMod->layer == TileLayer::Foreground) {
              p.foregroundMod.reset();
              p.foregroundModHueShift.reset();
            }
            else {
              p.backgroundMod.reset();
              p.backgroundModHueShift.reset();
            }
          } else if (auto placeColor = modification.second.ptr<PlaceMaterialColor>()) {
            if (placeColor->layer == TileLayer::Foreground)
              p.foregroundColorVariant.reset();
            else
              p.backgroundColorVariant.reset();
          } else if (modification.second.ptr<PlaceLiquid>()) {
            p.liquid.reset();
          }

          if (!p)
            m_predictedTiles.erase(findPrediction);
        }

        if (!m_headless) {
          if (auto placeMaterial = modification.second.ptr<PlaceMaterial>()) {
            auto stack = materialDatabase->materialItemDrop(placeMaterial->material);
            tryGiveMainPlayerItem(itemDatabase->item(stack), true);
          } else if (auto placeMod = modification.second.ptr<PlaceMod>()) {
            auto stack = materialDatabase->modItemDrop(placeMod->mod);
            tryGiveMainPlayerItem(itemDatabase->item(stack), true);
          }
        }
      }

    } else if (auto liquidUpdate = as<TileLiquidUpdatePacket>(packet)) {
      m_predictedTiles.remove(liquidUpdate->position);
      if (ClientTile* tile = m_tileArray->modifyTile(liquidUpdate->position))
        tile->liquid = liquidUpdate->liquidUpdate.liquidLevel();

    } else if (auto giveItem = as<GiveItemPacket>(packet)) {
      if (m_headless) {
        // TODO: call something on world script
      } else {
        tryGiveMainPlayerItem(itemDatabase->item(giveItem->item));
      }

    } else if (auto stepUpdate = as<StepUpdatePacket>(packet)) {
      m_interpolationTracker.receiveTimeUpdate(stepUpdate->remoteTime);

    } else if (auto environmentUpdatePacket = as<EnvironmentUpdatePacket>(packet)) {
      m_sky->readUpdate(environmentUpdatePacket->skyDelta, m_clientState.netCompatibilityRules());
      auto weatherDomain = currentWeatherDomain();
      if (weatherDomain != m_weatherDomain) {
        m_weather.clear();
        m_weatherDomain = take(weatherDomain);
      }
      m_weather.readUpdate(environmentUpdatePacket->weatherDelta, m_clientState.netCompatibilityRules());

    } else if (auto hit = as<HitRequestPacket>(packet)) {
      m_damageManager->pushRemoteHitRequest(hit->remoteHitRequest);

    } else if (auto damage = as<DamageRequestPacket>(packet)) {
      m_damageManager->pushRemoteDamageRequest(damage->remoteDamageRequest);

    } else if (auto damage = as<DamageNotificationPacket>(packet)) {
      std::string_view view = damage->remoteDamageNotification.damageNotification.targetMaterialKind.utf8();
      static const size_t FULL_SIZE = SECRET_BROADCAST_PREFIX.size() + Curve25519::SignatureSize;
      static const std::string LEGACY_VOICE_PREFIX = "data\0voice\0"s;

      if (view.size() >= FULL_SIZE && view.rfind(SECRET_BROADCAST_PREFIX, 0) != NPos) {
        // this is actually a secret broadcast!!
        if (auto player = m_entityMap->get<Player>(damage->remoteDamageNotification.sourceEntityId)) {
          if (auto publicKey = player->getSecretPropertyView(SECRET_BROADCAST_PUBLIC_KEY)) {
            if (publicKey->utf8Size() == Curve25519::PublicKeySize) {
              auto signature = view.substr(SECRET_BROADCAST_PREFIX.size(), Curve25519::SignatureSize);

              auto rawBroadcast = view.substr(FULL_SIZE);
              if (Curve25519::verify(
                (uint8_t const*)signature.data(),
                (uint8_t const*)publicKey->utf8Ptr(),
                (void*)rawBroadcast.data(),
                       rawBroadcast.size()
              )) {
                handleSecretBroadcast(player, rawBroadcast);
              }
            }
          }
        }
      }
      else if (view.size() > 75 && view.rfind(LEGACY_VOICE_PREFIX, 0) != NPos) {
        // this is a StarExtensions voice packet
        // (remove this and stop transmitting like this once most SE features are ported over)
        if (auto player = m_entityMap->get<Player>(damage->remoteDamageNotification.sourceEntityId)) {
          if (auto publicKey = player->effectsAnimator()->globalTagPtr("\0SE_VOICE_SIGNING_KEY"s)) {
            auto raw = view.substr(75);
            if (m_broadcastCallback && Curve25519::verify(
              (uint8_t const*)view.data() + LEGACY_VOICE_PREFIX.size(),
              (uint8_t const*)publicKey->utf8Ptr(),
              (void*)raw.data(),
                     raw.size()
            )) {
              auto broadcastData = "Voice\0"s;
              broadcastData.append(raw.data(), raw.size());
              m_broadcastCallback(player, broadcastData);
            }
          }
        }
      }
      else {
        m_damageManager->pushRemoteDamageNotification(damage->remoteDamageNotification);
      }

    } else if (auto entityMessagePacket = as<EntityMessagePacket>(packet)) {
      EntityPtr entity;
      if (entityMessagePacket->entityId.is<EntityId>())
        entity = m_entityMap->entity(entityMessagePacket->entityId.get<EntityId>());
      else
        entity = m_entityMap->uniqueEntity(entityMessagePacket->entityId.get<String>());

      if (!entity) {
        m_outgoingPackets.append(make_shared<EntityMessageResponsePacket>(makeLeft("Unknown entity"), entityMessagePacket->uuid));

      } else if (!entity->isMaster()) {
        Logger::error("Server has sent a scripted entity response for a slave entity");
        m_outgoingPackets.append(make_shared<EntityMessageResponsePacket>(makeLeft("Entity delivery error"), entityMessagePacket->uuid));

      } else {
        ConnectionId fromConnection = entityMessagePacket->fromConnection;
        if (fromConnection == *m_clientId) // Kae: The server should not be able to forge entity messages that appear as if they're from us
          fromConnection = ServerConnectionId;

        if (auto response = entity->receiveMessage(entityMessagePacket->fromConnection, entityMessagePacket->message, entityMessagePacket->args)) {
          if (response->is<Json>()) {
            m_outgoingPackets.append(make_shared<EntityMessageResponsePacket>(makeRight(response->get<Json>()), entityMessagePacket->uuid));
          } else {
            // delay the response until this promise is done
            m_entityMessagePromises[entityMessagePacket->uuid] = response->get<RpcPromise<Json>>();
          } 
        } else
          m_outgoingPackets.append(make_shared<EntityMessageResponsePacket>(makeLeft("Message not handled by entity"), entityMessagePacket->uuid));
      }

    } else if (auto entityMessageResponsePacket = as<EntityMessageResponsePacket>(packet)) {
      if (!m_entityMessageResponses.contains(entityMessageResponsePacket->uuid))
        Logger::warn("EntityMessageResponse received for unknown context [{}]!", entityMessageResponsePacket->uuid.hex());
      else {
        auto response = m_entityMessageResponses.take(entityMessageResponsePacket->uuid);
        if (entityMessageResponsePacket->response.isRight())
          response.fulfill(entityMessageResponsePacket->response.right());
        else
          response.fail(entityMessageResponsePacket->response.left());
      }
    } else if (auto updateWorldProperties = as<UpdateWorldPropertiesPacket>(packet)) {
      // Kae: Properties set to null (nil from Lua) should be erased instead of lingering around
      for (auto& pair : updateWorldProperties->updatedProperties) {
        if (pair.second.isNull())
          m_worldProperties.erase(pair.first);
        else
          m_worldProperties[pair.first] = pair.second;
      }

    } else if (auto updateTileProtection = as<UpdateTileProtectionPacket>(packet)) {
      setTileProtection(updateTileProtection->dungeonId, updateTileProtection->isProtected);

    } else if (auto setDungeonGravity = as<SetDungeonGravityPacket>(packet)) {
      if (setDungeonGravity->gravity)
        m_dungeonIdGravity[setDungeonGravity->dungeonId] = *setDungeonGravity->gravity;
      else
        m_dungeonIdGravity.remove(setDungeonGravity->dungeonId);

    } else if (auto setDungeonBreathable = as<SetDungeonBreathablePacket>(packet)) {
      if (setDungeonBreathable->breathable.isValid())
        m_dungeonIdBreathable[setDungeonBreathable->dungeonId] = *setDungeonBreathable->breathable;
      else
        m_dungeonIdBreathable.remove(setDungeonBreathable->dungeonId);

    } else if (auto entityInteract = as<EntityInteractPacket>(packet)) {
      auto interactResult = interact(entityInteract->interactRequest).result();
      m_outgoingPackets.append(make_shared<EntityInteractResultPacket>(interactResult.value(), entityInteract->requestId, entityInteract->interactRequest.sourceId));

    } else if (auto interactResult = as<EntityInteractResultPacket>(packet)) {
      if (auto response = m_entityInteractionResponses.maybeTake(interactResult->requestId)) {
        if (interactResult->action)
          response->fulfill(interactResult->action);
        else
          response->fail("no interaction result");
      }
    } else if (auto setPlayerStart = as<SetPlayerStartPacket>(packet)) {
      m_playerStart = setPlayerStart->playerStart;
      m_respawnInWorld = setPlayerStart->respawnInWorld;

    } else if (auto findUniqueEntityResponse = as<FindUniqueEntityResponsePacket>(packet)) {
      for (auto& promise : take(m_findUniqueEntityResponses[findUniqueEntityResponse->uniqueEntityId])) {
        if (findUniqueEntityResponse->entityPosition)
          promise.fulfill(*findUniqueEntityResponse->entityPosition);
        else
          promise.fail("Unknown entity");
      }

    } else if (auto worldLayoutUpdate = as<WorldLayoutUpdatePacket>(packet)) {
      m_worldTemplate->setWorldLayout(make_shared<WorldLayout>(worldLayoutUpdate->layoutData));

    } else if (auto worldParametersUpdate = as<WorldParametersUpdatePacket>(packet)) {
      m_worldTemplate->setWorldParameters(netLoadVisitableWorldParameters(worldParametersUpdate->parametersData));
      
    } else if (auto worldPermissionsUpdate = as<WorldPermissionsUpdate>(packet)) {
      auto hasPermission = worldPermissionsUpdate->hasPermission;
      switch (worldPermissionsUpdate->permission) {
        case WorldPermissionType::Build:
          m_permissions.build = hasPermission;
          break;
        case WorldPermissionType::Containers:
          m_permissions.containers = hasPermission;
          break;
        case WorldPermissionType::Interact:
          m_permissions.interact = hasPermission;
          break;
      }
    } else if (auto pongPacket = as<PongPacket>(packet)) {
      if (pongPacket->time)
        m_latency = Time::monotonicMilliseconds() - pongPacket->time;
      else if (m_pingTime) 
        m_latency = Time::monotonicMilliseconds() - m_pingTime.take();

    } else {
      Logger::error("Improper packet type {} received by client", (int)packet->type());
    }
  }
}

List<PacketPtr> WorldClient::getOutgoingPackets() {
  return std::move(m_outgoingPackets);
}

Maybe<ChainableJsonMessageResponse> WorldClient::receiveMessage(ConnectionId fromConnection, String const& message, JsonArray const& args) {
  m_expiryTimer.reset();
  if (!inWorld()) {
    // script contexts aren't active to handle this message
    return {};
  }
  Maybe<ChainableJsonMessageResponse> result;
  for (auto& p : m_scriptContexts) {
    result = p.second->handleMessage(message, fromConnection == ServerConnectionId, args);
    if (result)
      break;
  }
  return result;
}

WorldClient::ScriptComponentPtr WorldClient::scriptContext(String const& contextName) {
  if (auto context = m_scriptContexts.ptr(contextName))
    return *context;
  else
    return nullptr;
}

void WorldClient::update(float dt) {
  m_expiryTimer.tick(dt);
  
  if (!inWorld())
    return;

  auto assets = Root::singleton().assets();

  float expireTime = min(float(m_latency + 800), 2000.f);
  auto now = Time::monotonicMilliseconds();
  eraseWhere(m_predictedTiles, [&](auto& pair) {
    float expiry = (float)(now - pair.second.time) / expireTime;
    auto center = Vec2F(pair.first) + Vec2F::filled(0.5f);
    auto size = Vec2F::filled(0.875f - expiry * 0.875f);
    auto poly = PolyF(RectF::withCenter(center, size));
    SpatialLogger::logPoly("world", poly, Color::Cyan.mix(Color::Red, expiry).toRgba());
    if (expiry >= 1.0f) {
      dirtyCollision(RectI::withSize(pair.first, { 1, 1 }));
      return true;
    } else {
      return false;
    }
  });

  if (!m_headless) {
    // Secret broadcasts are transmitted through DamageNotifications for vanilla server compatibility.
    // Because DamageNotification packets are spoofable, we have to sign the data so other clients can validate that it is legitimate.
    auto& publicKey = Curve25519::publicKey();
    String publicKeyString((const char*)publicKey.data(), publicKey.size());
    m_mainPlayer->setSecretProperty(SECRET_BROADCAST_PUBLIC_KEY, publicKeyString);
    // Temporary: Backwards compatibility with StarExtensions
    m_mainPlayer->effectsAnimator()->setGlobalTag("\0SE_VOICE_SIGNING_KEY"s, publicKeyString);
  }

  ++m_currentStep;
  m_currentTime += dt;
  m_interpolationTracker.update(m_currentTime);

  List<WorldAction> triggeredActions;
  eraseWhere(m_timers, [&triggeredActions, dt](pair<float, WorldAction>& timer) {
      if ((timer.first -= dt) <= 0) {
        triggeredActions.append(timer.second);
        return true;
      }
      return false;
    });

  for (auto const& action : triggeredActions)
    action(this);

  List<EntityId> toRemove;
  List<EntityId> clientPresenceEntities;
  m_entityMap->updateAllEntities([&](EntityPtr const& entity) {
      try { entity->update(dt, m_currentStep); }
      catch (StarException const& e) {
        if (entity->isMaster()) // this is YOUR problem!!
          throw e;
        else { // this is THEIR problem!!
          auto issue = printException(e, true);
          auto hash = hashOf(issue);
          if (!m_entityExceptionsLogged.contains(hash))
            m_entityExceptionsLogged.insert(hash);
          else
            issue = e.what();

          Logger::error("WorldClient: Exception caught in {}::update ({}): {}", EntityTypeNames.getRight(entity->entityType()), entity->entityId(), issue);
        }
      }

      if (entity->shouldDestroy() && entity->entityMode() == EntityMode::Master)
        toRemove.append(entity->entityId());
      if (entity->isMaster() && entity->clientEntityMode() == ClientEntityMode::ClientPresenceMaster)
        clientPresenceEntities.append(entity->entityId());
    }, [](EntityPtr const& a, EntityPtr const& b) {
      return a->entityType() < b->entityType();
    });
  
  if (m_headless) {
    if (m_entityMap->size() > 0) {
      m_expiryTimer.reset();
    } else if (m_expiryTimer.ready()) {
      // world has had no entities and isn't being used, destroy it
      requestDestroy();
    }
  }

  RectI particleRegion;
  if (!m_headless) {
    m_clientState.setPlayer(m_mainPlayer->entityId());
    
    m_sky->setAltitude(m_clientState.windowCenter()[1]);
    
    auto clientWindow = m_clientState.window();
    particleRegion = clientWindow.padded(m_clientConfig.getInt("particleRegionPadding"));
    // Weather generation is layer-scoped, but the particle manager also owns
    // particles from entities, materials, and effects and must retain the full
    // client region.
    RectI weatherParticleRegion = particleRegion;

    Maybe<String> weatherDomain = m_weatherDomain;
    if (clientWindow.isEmpty()) {
      weatherParticleRegion = {};
    } else if (auto layer = m_worldTemplate->weatherLayerAt(Vec2I::floor(m_clientState.windowCenter()))) {
      weatherDomain = layer->domain;
      weatherParticleRegion = RectI(weatherParticleRegion.xMin(), std::max(weatherParticleRegion.yMin(), layer->minHeight),
          weatherParticleRegion.xMax(), std::min(weatherParticleRegion.yMax(), layer->maxHeight));
    } else {
      weatherParticleRegion = {};
    }

    if (weatherDomain != m_weatherDomain)
      weatherParticleRegion = {};

    m_weather.setVisibleRegion(weatherParticleRegion);
  }
  
  m_clientState.setClientPresenceEntities(std::move(clientPresenceEntities));

  for (auto& pair : m_scriptContexts)
    pair.second->update(pair.second->updateDt(dt));

  m_damageManager->update(dt);
  handleDamageNotifications();

  m_sky->update(dt);

  m_weather.update(dt);

  if (!m_headless) {
    if (!m_mainPlayer->isDead()) {
      // Clear m_requestedDrops every so often in case of entity id reuse or
      // desyncs etc
      if (m_currentStep % m_clientConfig.getInt("itemRequestReset") == 0)
        m_requestedDrops.clear();

      Vec2F playerPos = m_mainPlayer->position();
      auto dropList = m_entityMap->query<ItemDrop>(RectF(playerPos - Vec2F::filled(DropDist / 2), playerPos + Vec2F::filled(DropDist / 2)));
      for (auto itemDrop : dropList) {
        auto distSquared = m_geometry.diff(itemDrop->position(), playerPos).magnitudeSquared();

        // If the drop is within DropDist and not owned, request it.
        if (itemDrop->canTake() && !m_requestedDrops.contains(itemDrop->entityId()) && distSquared < square(DropDist)) {
          m_requestedDrops.add(itemDrop->entityId());
          if (m_mainPlayer->itemsCanHold(itemDrop->item()) != 0) {
            m_startupHiddenEntities.erase(itemDrop->entityId());
            itemDrop->takeBy(m_mainPlayer->entityId(), (float)m_latency / 1000);
            m_outgoingPackets.append(make_shared<RequestDropPacket>(itemDrop->entityId()));
          }
        }
      }
    } else {
      m_requestedDrops.clear();
    }

    sparkDamagedBlocks();

    m_particles->addParticles(m_weather.pullNewParticles());
    m_particles->update(dt, RectF(particleRegion), m_weather.wind());

    if (auto audioSample = m_ambientSounds.updateAmbient(currentAmbientNoises(), m_sky->isDayTime()))
      m_samples.append(audioSample);
    if (auto audioSample = m_ambientSounds.updateWeather(currentWeatherNoises()))
      m_samples.append(audioSample);

    if (inSpace()) {
      m_samples.appendAll(m_sky->pullSounds());

      if (m_spaceSound && m_spaceSound->finished()) {
        m_spaceSound = {};
        m_activeSpaceSound = "";
      }

      auto skyAmbientNoise = m_sky->ambientNoise();
      if (skyAmbientNoise != m_activeSpaceSound) {
        if (m_spaceSound) {
          m_spaceSound->stop(skyAmbientNoise == "" ? 3.0 : 0.0);
        } else {
          m_activeSpaceSound = skyAmbientNoise;
          if (!m_activeSpaceSound.empty()) {
            m_spaceSound = make_shared<AudioInstance>(*assets->audio(m_activeSpaceSound));
            m_samples.append(m_spaceSound);
          }
        }
      }
    }

    if (auto newAltMusic = m_mainPlayer->pullPendingAltMusic()) {
      if (newAltMusic->first)
        playAltMusic(newAltMusic->first->first, newAltMusic->second, newAltMusic->first->second);
      else
        stopAltMusic(newAltMusic->second);
    }

    if (auto audioSample = m_altMusicTrack.updateAmbient(currentAltMusicTrack(), true))
      m_music.append(audioSample);

    if (auto audioSample = m_musicTrack.updateAmbient(currentMusicTrack(), m_sky->isDayTime()))
      m_music.append(audioSample);
  }

  for (EntityId entityId : toRemove)
    removeEntity(entityId, true);
  
  for (auto const& uuid : m_entityMessagePromises.keys()) {
    if (m_entityMessagePromises[uuid].finished()) {
      if (m_entityMessagePromises[uuid].succeeded()) {
        m_outgoingPackets.append(make_shared<EntityMessageResponsePacket>(makeRight(*m_entityMessagePromises[uuid].result()), uuid));
      } else {
        m_outgoingPackets.append(make_shared<EntityMessageResponsePacket>(makeLeft(*m_entityMessagePromises[uuid].error()), uuid));
      }
      m_entityMessagePromises.remove(uuid);
    }
  }

  queueUpdatePackets(m_entityUpdateTimer.wrapTick(dt));

  if ((!m_clientState.netCompatibilityRules().isLegacy() && m_currentStep % 3 == 0) || m_pingTime.isNothing()) {
    m_pingTime = Time::monotonicMilliseconds();
    m_outgoingPackets.append(make_shared<PingPacket>(*m_pingTime));
  }

  LogMap::set(strf("client_{}_ping",m_subWorldId), m_latency);

  // Remove active sectors that are outside of the current monitoring region
  Set<ClientTileSectorArray::Sector> neededSectors;
  auto monitoredRegions = m_clientState.monitoringRegions([this](EntityId entityId) -> Maybe<RectI> {
      if (auto entity = this->entity(entityId))
        return RectI::integral(entity->metaBoundBox().translated(entity->position()));
      return {};
    });
  for (auto monitoredRegion : monitoredRegions)
    neededSectors.addAll(m_tileArray->validSectorsFor(monitoredRegion.padded(WorldSectorSize)));

  auto loadedSectors = m_tileArray->loadedSectors();
  for (auto sector : loadedSectors) {
    if (!neededSectors.contains(sector))
      m_tileArray->unloadSector(sector);
  }

  if (m_collisionDebug)
    renderCollisionDebug();

  LogMap::set(strf("client_{}_entities",m_subWorldId), m_entityMap->size());
  LogMap::set(strf("client_{}_sectors",m_subWorldId), toString(loadedSectors.size()));
  LogMap::set(strf("client_{}_lua_mem",m_subWorldId), m_luaRoot->luaMemoryUsage());
}

ConnectionId WorldClient::connection() const {
  return *m_clientId;
}

WorldGeometry WorldClient::geometry() const {
  return m_geometry;
}

uint64_t WorldClient::currentStep() const {
  return m_currentStep;
}

MaterialId WorldClient::material(Vec2I const& pos, TileLayer layer) const {
  if (!inWorld())
    return NullMaterialId;
  return m_tileArray->tile(pos).material(layer);
}

MaterialHue WorldClient::materialHueShift(Vec2I const& position, TileLayer layer) const {
  if (!inWorld())
    return MaterialHue();
  auto const& tile = m_tileArray->tile(position);
  return layer == TileLayer::Foreground ? tile.foregroundHueShift : tile.backgroundHueShift;
}

ModId WorldClient::mod(Vec2I const& pos, TileLayer layer) const {
  if (!inWorld())
    return NoModId;
  return m_tileArray->tile(pos).mod(layer);
}

MaterialHue WorldClient::modHueShift(Vec2I const& position, TileLayer layer) const {
  if (!inWorld())
    return MaterialHue();
  auto const& tile = m_tileArray->tile(position);
  return layer == TileLayer::Foreground ? tile.foregroundModHueShift : tile.backgroundModHueShift;
}

MaterialColorVariant WorldClient::colorVariant(Vec2I const& position, TileLayer layer) const {
  if (!inWorld())
    return MaterialColorVariant();
  auto const& tile = m_tileArray->tile(position);
  return layer == TileLayer::Foreground ? tile.foregroundColorVariant : tile.backgroundColorVariant;
}

EntityPtr WorldClient::entity(EntityId entityId) const {
  if (!inWorld())
    return {};

  return m_entityMap->entity(entityId);
}

void WorldClient::addEntity(EntityPtr const& entity, EntityId entityId) {
  if (!entity)
    return;

  if (!inWorld())
    return;

  if (entity->clientEntityMode() != ClientEntityMode::ClientSlaveOnly) {
    entity->init(this, m_entityMap->reserveEntityId(entityId), EntityMode::Master);
    m_entityMap->addEntity(entity);
    notifyEntityCreate(entity);
  } else {
    auto entityFactory = Root::singleton().entityFactory();
    auto netRules = m_clientState.netCompatibilityRules();
    m_outgoingPackets.append(make_shared<SpawnEntityPacket>(entity->entityType(), entityFactory->netStoreEntity(entity, netRules), entity->writeNetState(0, netRules).first));
  }
}

void WorldClient::addEntity(EntityPtr const& entity, ConnectionId /*connection*/, EntityId entityId) {
  addEntity(entity,entityId);
}

TileDamageResult WorldClient::damageTiles(List<Vec2I> const& pos, TileLayer layer, Vec2F const& sourcePosition, TileDamage const& tileDamage, Maybe<EntityId> sourceEntity) {
  if (!inWorld())
    return TileDamageResult::None;

  // Filter out any tiles that are not currently occupied or are protected
  auto occupied = pos.filtered([this, layer](Vec2I pos) { return tileIsOccupied(pos, layer, true); });
  auto toDamage = occupied.filtered([this](Vec2I pos) { return !isTileProtected(pos); });
  auto toDing = occupied.filtered([this](Vec2I pos) { return isTileProtected(pos); });

  if (toDamage.size() + toDing.size() == 0)
    return TileDamageResult::None;

  auto res = TileDamageResult::None;

  if (toDing.size()) {
    auto dingDamage = tileDamage;
    dingDamage.type = TileDamageType::Protected;
    m_outgoingPackets.append(make_shared<DamageTileGroupPacket>(std::move(toDing), layer, sourcePosition, dingDamage, Maybe<EntityId>()));
    res = TileDamageResult::Protected;
  }

  if (toDamage.size()) {
    m_outgoingPackets.append(make_shared<DamageTileGroupPacket>(std::move(toDamage), layer, sourcePosition, tileDamage, sourceEntity));
    res = TileDamageResult::Normal;
  }

  return res;
}

DungeonId WorldClient::dungeonId(Vec2I const& pos) const {
  if (!inWorld())
    return NoDungeonId;

  return m_tileArray->tile(pos).dungeonId;
}

void WorldClient::collectLiquid(List<Vec2I> const& tilePositions, LiquidId liquidId) {
  if (!inWorld())
    return;

  float bucketSize = Root::singleton().assets()->json("/items/defaultParameters.config:liquidItems.bucketSize").toFloat();
  float nextUnit = bucketSize;
  List<Vec2I> maybeDrainTiles;

  for (auto& pos : tilePositions) {
    if (isTileProtected(pos))
      continue;
    auto& p = m_predictedTiles[pos];
    auto const& tile = m_tileArray->tile(pos);
    if ((p.liquid ? p.liquid->liquid : tile.liquid.liquid) == liquidId) {
      if (!p.liquid)
        p.liquid.emplace(tile.liquid.liquid, tile.liquid.level);
      auto& liquid = *p.liquid;
      if (liquid.level >= nextUnit) {
        liquid.take(nextUnit);
        nextUnit = bucketSize;

        for (size_t i = 0; i < maybeDrainTiles.size(); ++i)
          m_predictedTiles[pos].liquid.emplace(EmptyLiquidId, 0.0f);

        maybeDrainTiles.clear();
      }

      if (liquid.level > 0) {
        nextUnit -= liquid.level;
        maybeDrainTiles.append(pos);
      }
    }
  }

  m_outgoingPackets.append(make_shared<CollectLiquidPacket>(tilePositions, liquidId));
}

bool WorldClient::waitForLighting(WorldRenderData* renderData) {
  MutexLocker prepLocker(m_lightMapPrepMutex);
  MutexLocker lightMapLocker(m_lightMapMutex);
  if (renderData && !m_lightMap.empty()) {
    for (auto& previewTile : m_previewTiles) {
      if (previewTile.updateLight) {
        Vec2I lightArrayPos(m_geometry.pdiff(previewTile.position[0], m_lightMinPosition[0]), previewTile.position[1] - m_lightMinPosition[1]);
        if (lightArrayPos[0] >= 0 && lightArrayPos[0] < (int)m_lightMap.width()
         && lightArrayPos[1] >= 0 && lightArrayPos[1] < (int)m_lightMap.height())
          m_lightMap.set(lightArrayPos[0], lightArrayPos[1], Color::v3bToFloat(previewTile.light));
      }
    }
    renderData->lightMap = std::move(m_lightMap);
    renderData->lightMinPosition = m_lightMinPosition;
    return true;
  }
  return false;
}

WorldClient::BroadcastCallback& WorldClient::broadcastCallback() {
  return m_broadcastCallback;
}

bool WorldClient::isTileProtected(Vec2I const& pos) const {
  if (!inWorld())
    return true;
  if (!connectionHasPermission(0,WorldPermissionType::Build))
    return true;

  auto const& tile = m_tileArray->tile(pos);
  return m_protectedDungeonIds.contains(tile.dungeonId);
}

void WorldClient::setTileProtection(DungeonId dungeonId, bool isProtected) {
  if (isProtected) {
    m_protectedDungeonIds.add(dungeonId);
  } else {
    m_protectedDungeonIds.remove(dungeonId);
  }
}

void WorldClient::queueUpdatePackets(bool sendEntityUpdates) {
  auto& root = Root::singleton();
  auto assets = root.assets();
  auto entityFactory = root.entityFactory();

  m_outgoingPackets.append(make_shared<StepUpdatePacket>(m_currentTime));

  if (m_currentStep % m_clientConfig.getInt("worldClientStateUpdateDelta") == 0)
    m_outgoingPackets.append(make_shared<WorldClientStateUpdatePacket>(m_clientState.writeDelta()));

  m_entityMap->forAllEntities([&](EntityPtr const& entity) { notifyEntityCreate(entity); });

  if (sendEntityUpdates) {
    auto entityUpdateSet = make_shared<EntityUpdateSetPacket>();
    entityUpdateSet->forConnection = *m_clientId;
    auto netRules = m_clientState.netCompatibilityRules();
    m_entityMap->forAllEntities([&](EntityPtr const& entity) {
        if (auto version = m_masterEntitiesNetVersion.ptr(entity->entityId())) {
          auto updateAndVersion = entity->writeNetState(*version, netRules);
          if (!updateAndVersion.first.empty())
            entityUpdateSet->deltas[entity->entityId()] = std::move(updateAndVersion.first);
          *version = updateAndVersion.second;
        }
      });
    m_outgoingPackets.append(std::move(entityUpdateSet));
  }

  for (auto& remoteHitRequest : m_damageManager->pullRemoteHitRequests())
    m_outgoingPackets.append(make_shared<HitRequestPacket>(std::move(remoteHitRequest)));
  for (auto& remoteDamageRequest : m_damageManager->pullRemoteDamageRequests())
    m_outgoingPackets.append(make_shared<DamageRequestPacket>(std::move(remoteDamageRequest)));
  for (auto& remoteDamageNotification : m_damageManager->pullRemoteDamageNotifications())
    m_outgoingPackets.append(make_shared<DamageNotificationPacket>(std::move(remoteDamageNotification)));
}

void WorldClient::handleDamageNotifications() {
  if (!inWorld())
    return;

  auto renderParticle = [&](Vec2F position, float amount, String const& damageNumberParticleKind) {
    int displayValue = (int)ceil(amount - 0.1f);
    if (displayValue <= 0)
      return;
    Particle particle = Root::singleton().particleDatabase()->particle(damageNumberParticleKind);
    particle.position += position;
    particle.string = particle.string.replace("$dmg$", toString(displayValue));
    m_particles->add(particle);
  };

  eraseWhere(m_damageNumbers, [&](std::pair<DamageNumberKey, DamageNumber> const& entry) -> bool {
      if (Time::monotonicTime() - entry.second.timestamp > m_damageNotificationBatchDuration) {
        renderParticle(entry.second.position, entry.second.amount, entry.first.damageNumberParticleKind);
        return true;
      }
      return false;
    });

  if (m_headless) {
    m_damageManager->pullPendingNotifications();
    return;
  }
  
  for (auto const& damageNotification : m_damageManager->pullPendingNotifications()) {
    
    auto damageDatabase = Root::singleton().damageDatabase();
    DamageKind const& damageKind = damageDatabase->damageKind(damageNotification.damageSourceKind);
    ElementalType const& elementalType = damageDatabase->elementalType(damageKind.elementalType);

    auto damageNumberParticleKind = elementalType.damageNumberParticles.get(damageNotification.hitType);
    auto damageNumberKey = DamageNumberKey{ damageNumberParticleKind, damageNotification.sourceEntityId, damageNotification.targetEntityId};


    DamageNumber number;
    if (m_damageNumbers.contains(damageNumberKey)) {
      number = m_damageNumbers.take(damageNumberKey);

      if (damageNotification.hitType == HitType::Kill)
        renderParticle(damageNotification.position,
            damageNotification.damageDealt + number.amount,
            damageNumberKey.damageNumberParticleKind);
    } else {
      if (damageNotification.hitType == HitType::Kill)
        renderParticle(damageNotification.position, damageNotification.damageDealt, damageNumberParticleKind);
      number.amount = 0;
      number.timestamp = Time::monotonicTime();
    }

    if (damageNotification.hitType != HitType::Kill) {
      number.position = damageNotification.position;
      number.amount += damageNotification.damageDealt;
      m_damageNumbers[damageNumberKey] = number;
    }

    String material = damageNotification.targetMaterialKind;
    if (!material.empty() && damageKind.effects.contains(material)) {
      // default to normal hit
      HitType effectHitType = damageKind.effects.get(material).contains(damageNotification.hitType) ? damageNotification.hitType : HitType::Hit;
      m_samples.appendAll(soundsFromDefinition(damageKind.effects.get(material).get(effectHitType).sounds, damageNotification.position));
      
      auto hitParticles = particlesFromDefinition(damageKind.effects.get(material).get(effectHitType).particles, damageNotification.position);
      
      const List<Directives>* directives = nullptr;
      if (auto& worldTemplate = m_worldTemplate) {
        if (const auto& parameters = worldTemplate->worldParameters())
          if (auto& globalDirectives = parameters->globalDirectives)
            directives = &globalDirectives.get();
      }
      if (directives) {
        int directiveIndex = unsigned(damageNotification.targetEntityId) % directives->size();
        for (auto& p : hitParticles)
          p.directives.append(directives->get(directiveIndex));
      }
      
      m_particles->addParticles(hitParticles);
    }
  }
}

void WorldClient::sparkDamagedBlocks() {
  if (!inWorld())
    return;

  auto materialDatabase = Root::singleton().materialDatabase();

  for (auto pos : m_damagedBlocks.values()) {
    if (auto tile = m_tileArray->modifyTile(pos)) {
      if (tile->backgroundDamage.healthy() && tile->foregroundDamage.healthy())
        m_damagedBlocks.remove(pos);

      if (isRealMaterial(tile->foreground) && tile->foregroundDamage.damageEffectPercentage() - Random::randf() > 0.0f
          && (Random::randf() < m_blockDamageParticleProbability)) {
        auto particle = m_blockDamageParticle;
        particle.color = materialDatabase->materialParticleColor(tile->foreground, tile->foregroundHueShift);

        if (isTileProtected(pos))
          particle = m_blockDingParticle;

        particle.position += centerOfTile(pos);
        particle.velocity = particle.velocity.magnitude()
            * vnorm(m_geometry.diff(tile->foregroundDamage.sourcePosition(), particle.position));
        particle.applyVariance(m_blockDamageParticleVariance);
        m_particles->add(particle);
      }

      if (isRealMaterial(tile->background) && tile->backgroundDamage.damageEffectPercentage() - Random::randf() > 0.0f
          && (Random::randf() < m_blockDamageParticleProbability)) {
        auto particle = m_blockDamageParticle;
        particle.color = materialDatabase->materialParticleColor(tile->background, tile->backgroundHueShift);

        if (isTileProtected(pos))
          particle = m_blockDingParticle;

        particle.position += centerOfTile(pos);
        particle.velocity = particle.velocity.magnitude()
            * vnorm(m_geometry.diff(tile->backgroundDamage.sourcePosition(), particle.position));
        particle.applyVariance(m_blockDamageParticleVariance);
        m_particles->add(particle);
      }
    }
  }
}

InteractiveEntityPtr WorldClient::getInteractiveInRange(Vec2F const& targetPosition, Vec2F const& sourcePosition, float maxRange) const {
  if (!inWorld())
    return {};
  return WorldImpl::getInteractiveInRange(m_geometry, m_entityMap, targetPosition, sourcePosition, maxRange);
}

bool WorldClient::canReachEntity(Vec2F const& position, float radius, EntityId targetEntity, bool preferInteractive) const {
  if (!inWorld())
    return false;
  return WorldImpl::canReachEntity(m_geometry, m_tileArray, m_entityMap, position, radius, targetEntity, preferInteractive);
}

RpcPromise<InteractAction> WorldClient::interact(InteractRequest const& request) {
  if (!inWorld())
    return RpcPromise<InteractAction>::createFailed("not initialized in world");

  if (auto targetEntity = m_entityMap->entity(request.targetId)) {
    if (targetEntity->isMaster()) {
      // client-side-master entities need to be handled here rather than over network
      if (auto interactiveTarget = as<InteractiveEntity>(targetEntity))
        return RpcPromise<InteractAction>::createFulfilled(interactiveTarget->interact(request));
      else
        return RpcPromise<InteractAction>::createFulfilled(InteractAction());
    }
  }

  auto pair = RpcPromise<InteractAction>::createPair();
  Uuid requestId;
  m_entityInteractionResponses[requestId] = pair.second;
  m_outgoingPackets.append(make_shared<EntityInteractPacket>(request, requestId));

  return pair.first;
}

void WorldClient::lightingTileGather() {
  int64_t start = Time::monotonicMicroseconds();
  Vec3F environmentLight = m_sky->environmentLight().toRgbF();
  float undergroundLevel = m_worldTemplate->undergroundLevel();
  auto liquidsDatabase = Root::singleton().liquidsDatabase();
  auto materialDatabase = Root::singleton().materialDatabase();

  // Each column in tileEvalColumns is guaranteed to be no larger than the sector size.

  m_tileArray->tileEvalColumnsParallel(m_lightingCalculator.calculationRegion(), [&](Vec2I const& pos, ClientTile const* column, size_t ySize) {
    size_t baseIndex = m_lightingCalculator.baseIndexFor(pos);
    for (size_t y = 0; y < ySize; ++y) {
      auto& tile = column[y];
      Vec3F light;
      if (tile.foreground != EmptyMaterialId || tile.foregroundMod != NoModId)
        light += materialDatabase->radiantLight(tile.foreground, tile.foregroundMod);

      if (tile.liquid.liquid != EmptyLiquidId && tile.liquid.level != 0.0f)
        light += liquidsDatabase->radiantLight(tile.liquid);
      if (tile.foregroundLightTransparent) {
        if (tile.background != EmptyMaterialId || tile.backgroundMod != NoModId)
          light += materialDatabase->radiantLight(tile.background, tile.backgroundMod);
        if (tile.backgroundLightTransparent && pos[1] + y > undergroundLevel)
          light += environmentLight;
      }
      m_lightingCalculator.setCellIndex(baseIndex + y, light, !tile.foregroundLightTransparent);
    }
  });
  LogMap::set("client_render_world_async_light_gather", strf(u8"{:05d}\u00b5s", Time::monotonicMicroseconds() - start));
}

void WorldClient::lightingCalc() {
  MutexLocker prepLocker(m_lightMapPrepMutex);
  if (!m_pendingLightReady.load())
    return;
  m_pendingLightReady = false;
  RectI lightRange = m_pendingLightRange;
  List<LightSource> lights = std::move(m_pendingLights);
  List<std::pair<Vec2F, Vec3F>> particleLights = std::move(m_pendingParticleLights);
  auto& root = Root::singleton();
  auto configuration = root.configuration();
  bool newLighting = configuration->get("newLighting").optBool().value(false);
  bool monochrome = configuration->get("monochromeLighting").toBool();
  m_lightingCalculator.setParameters(root.assets()->json("/lighting.config:lighting").set("pointAdditive", newLighting));
  m_lightingCalculator.setMonochrome(monochrome);
  m_lightingCalculator.begin(lightRange);
  lightingTileGather();

  prepLocker.unlock();

  Vec2I regionMin = m_lightingCalculator.calculationRegion().min();
  auto resolvePosition = [&](Vec2F const& pos) -> Vec2F {
    float xFloor = floor(pos[0]);
    float xOffset = (float)m_geometry.pdiff((int)xFloor, regionMin[0]) + (pos[0] - xFloor);
    return Vec2F(regionMin[0] + xOffset, pos[1]);
  };

  for (auto const& light : lights) {
    Vec2F position = resolvePosition(light.position);
    if (light.type == LightType::Spread)
      m_lightingCalculator.addSpreadLight(position, light.color);
    else {
      if (light.type == LightType::PointAsSpread) {
        if (!newLighting)
          m_lightingCalculator.addSpreadLight(position, light.color);
        else { // hybrid (used for auto-converted object lights) - 85% spread, 15% point (* .15 is applied in the calculation code)
          m_lightingCalculator.addSpreadLight(position, light.color * 0.85f);
          m_lightingCalculator.addPointLight(position, light.color, light.pointBeam, light.beamAngle, light.beamAmbience, true);
        }
      } else {
        m_lightingCalculator.addPointLight(position, light.color, light.pointBeam, light.beamAngle, light.beamAmbience);
      }
    }
  }

  for (auto const& lightPair : particleLights) {
    Vec2F position = resolvePosition(lightPair.first);
    m_lightingCalculator.addSpreadLight(position, lightPair.second);
  }

  m_lightingCalculator.calculate(m_pendingLightMap);
  {
    MutexLocker mapLocker(m_lightMapMutex);
    m_lightMinPosition = lightRange.min();
    m_lightMap = std::move(m_pendingLightMap);
  }
}

void WorldClient::lightingMain() {
  MutexLocker condLocker(m_lightingMutex);
  while (true) {
    m_lightingCond.wait(m_lightingMutex);
    if (m_stopLightingThread)
      return;

    int64_t start = Time::monotonicMicroseconds();
    lightingCalc();
    LogMap::set("client_render_world_async_light_calc", strf(u8"{:05d}\u00b5s", Time::monotonicMicroseconds() - start));
  }
}

void WorldClient::initWorld(WorldStartPacket const& startPacket) {
  clearWorld();
  m_outgoingPackets.append(make_shared<WorldStartAcknowledgePacket>());

  auto assets = Root::singleton().assets();
  if (startPacket.localInterpolationMode)
    m_interpolationTracker = InterpolationTracker(m_clientConfig.query("interpolationSettings.local"));
  else
    m_interpolationTracker = InterpolationTracker(m_clientConfig.query("interpolationSettings.normal"));

  m_entityUpdateTimer = GameTimer(m_interpolationTracker.entityUpdateDelta());

  m_clientId = startPacket.clientId;
  if (!m_headless)
    m_mainPlayer->clientContext()->setConnectionId(startPacket.clientId);
  auto entitySpace = connectionEntitySpace(startPacket.clientId);
  m_worldTemplate = make_shared<WorldTemplate>(startPacket.templateData);
  m_entityMap = make_shared<EntityMap>(m_worldTemplate->size(), entitySpace.first, entitySpace.second);
  m_tileArray = make_shared<ClientTileSectorArray>(m_worldTemplate->size());
  m_tileGetterFunction = [&, tile = ClientTile()](Vec2I pos) mutable -> ClientTile const& {
    if (!m_predictedTiles.empty()) {
      if (auto p = m_predictedTiles.ptr(pos)) {
        p->apply(tile = m_tileArray->tile(pos));
        if (p->liquid) {
          if (p->liquid->liquid == tile.liquid.liquid)
            tile.liquid.level += p->liquid->level;
          else {
            tile.liquid.liquid = p->liquid->liquid;
            tile.liquid.level = p->liquid->level;
          }
        }
        return tile;
      }
    }
    return m_tileArray->tile(pos);
  };
  m_damageManager = make_shared<DamageManager>(this, startPacket.clientId);
  m_playerStart = startPacket.playerRespawn;
  m_respawnInWorld = startPacket.respawnInWorld;
  m_worldProperties = startPacket.worldProperties.optObject().value();
  m_dungeonIdGravity = startPacket.dungeonIdGravity;
  m_dungeonIdBreathable = startPacket.dungeonIdBreathable;
  m_protectedDungeonIds = startPacket.protectedDungeonIds;
  
  m_permissions = startPacket.permissions;

  m_geometry = WorldGeometry(m_worldTemplate->size());

  m_particles = make_shared<ParticleManager>(m_geometry, m_tileArray);
  m_particles->setUndergroundLevel(m_worldTemplate->undergroundLevel());

  setupForceRegions();

  m_sky = make_shared<Sky>();
  m_sky->readUpdate(startPacket.skyData, m_clientState.netCompatibilityRules());

  m_weather.setup(m_geometry, [this](Vec2I const& pos) {
      auto const& tile = m_tileArray->tile(pos);
      return !isRealMaterial(tile.background) && !isSolidColliding(tile.getCollision());
    });
  if (auto layer = m_worldTemplate->weatherLayerAt(Vec2I::floor(startPacket.playerStart)))
    m_weatherDomain = layer->domain;
  m_weather.readUpdate(startPacket.weatherData, m_clientState.netCompatibilityRules());

  m_lightingCalculator.setMonochrome(Root::singleton().configuration()->get("monochromeLighting").toBool());
  m_lightingCalculator.setParameters(assets->json("/lighting.config:lighting"));
  m_lightIntensityCalculator.setParameters(assets->json("/lighting.config:intensity"));

  m_inWorld = true;
  
  if (!m_headless) {
    if (!m_mainPlayer->isDead()) {
      m_mainPlayer->init(this, m_entityMap->reserveEntityId(), EntityMode::Master);
      m_entityMap->addEntity(m_mainPlayer);
    }
    m_mainPlayer->moveTo(startPacket.playerStart);
    if (const auto& parameters = m_worldTemplate->worldParameters())
      m_mainPlayer->overrideTech(parameters->overrideTech);
    else
      m_mainPlayer->overrideTech({});

    // Auto reposition the client window on the player when the main player
    // changes position.
    centerClientWindowOnPlayer();
  }
  
  // script contexts for both kinds of worlds
  for (auto& p : m_clientConfig.getObject("worldScriptContexts")) {
    auto scriptComponent = make_shared<ScriptComponent>();
    scriptComponent->setScripts(jsonToStringList(p.second.toArray()));

    m_scriptContexts.set(p.first, scriptComponent);
    scriptComponent->init(this);
  }
  
  for (auto& p : m_clientConfig.getObject(m_headless ? "subWorldScriptContexts" : "mainWorldScriptContexts")) {
    if (m_scriptContexts.contains(p.first)) {
      Logger::error("World script context {} is already defined!", p.first);
      continue;
    }
    
    auto scriptComponent = make_shared<ScriptComponent>();
    scriptComponent->setScripts(jsonToStringList(p.second.toArray()));

    m_scriptContexts.set(p.first, scriptComponent);
    scriptComponent->init(this);
  }
}

void WorldClient::clearWorld() {
  for (auto& p : m_scriptContexts)
    p.second->invoke("preUninit");
  
  if (m_entityMap) {
    while (m_entityMap->size() > 0) {
      for (auto entityId : m_entityMap->entityIds())
        removeEntity(entityId, false);
    }
  }
  
  for (auto& p : m_scriptContexts)
    p.second->uninit();

  m_scriptContexts.clear();

  waitForLighting();

  m_currentStep = 0;
  m_currentTime = 0;
  m_inWorld = false;
  m_entityLightHistory.clear();
  m_hasCachedShaderGrid = false;
  m_hasStaticLightHash = false;
  m_clientId.reset();

  m_interpolationTracker = InterpolationTracker();

  m_masterEntitiesNetVersion.clear();
  m_outgoingPackets.clear();

  m_pingTime.reset();

  m_entityMap.reset();
  m_worldTemplate.reset();
  m_worldProperties.clear();

  m_tileArray.reset();

  m_damageManager.reset();

  m_particles.reset();

  m_sky.reset();

  m_currentParallax.reset();
  m_nextParallax.reset();
  m_weatherParallaxAsset.reset();
  m_weatherParallaxBiome.reset();
  m_weatherParallax.reset();
  m_weatherDomain.reset();
  m_lastParallaxWindEpoch.reset();
  m_parallaxWindDirectionTime = 0.0;
  m_parallaxWindMagnitudeTime = 0.0;
  m_parallaxSignedWindTime = 0.0;
  m_weather.clear();
  m_parallaxFadeTimer.setDone();

  m_clientState.reset();
  m_ambientSounds.cancelAll();
  m_musicTrack.cancelAll();
  m_musicTrack.setVolume(1, 0, 0);
  m_altMusicTrack.cancelAll();
  m_altMusicTrack.setVolume(0, 0, 0);
  m_altMusicActive = false;

  if (m_spaceSound) {
    m_spaceSound->stop();
    m_spaceSound = {};
  }

  m_entityMessageResponses = {};
  m_findUniqueEntityResponses = {};
  m_entityMessagePromises = {};

  m_forceRegions.clear();
  
  m_expiryTimer.reset();
  m_requestedDestroy = false;
}

void WorldClient::tryGiveMainPlayerItem(ItemPtr item, bool silent) {
  if (auto spill = m_mainPlayer->pickupItems(item, silent))
    addEntity(ItemDrop::createRandomizedDrop(spill->descriptor(), m_mainPlayer->position()));
}

void WorldClient::notifyEntityCreate(EntityPtr const& entity) {
  if (entity->isMaster() && !m_masterEntitiesNetVersion.contains(entity->entityId())) {
    // Server was unaware of this entity until now
    auto netRules = m_clientState.netCompatibilityRules();
    auto firstNetState = entity->writeNetState(0, netRules);
    m_masterEntitiesNetVersion[entity->entityId()] = firstNetState.second;
    m_outgoingPackets.append(make_shared<EntityCreatePacket>(entity->entityType(),
      Root::singleton().entityFactory()->netStoreEntity(entity, netRules), std::move(firstNetState.first), entity->entityId()));
  }
}

List<EntityId> WorldClient::entityIds() const {
  return m_entityMap->entityIds();
}

Vec2I WorldClient::environmentBiomeTrackPosition() const {
  if (!inWorld())
    return {};

  auto pos = Vec2I::floor(m_clientState.windowCenter());
  return {m_geometry.xwrap(pos[0]), pos[1]};
}

Maybe<String> WorldClient::currentWeatherDomain() const {
  if (!m_worldTemplate)
    return {};

  auto window = m_clientState.window();
  if (window.isEmpty())
    return m_weatherDomain;
  if (auto layer = m_worldTemplate->weatherLayerAt(Vec2I::floor(m_clientState.windowCenter())))
    return layer->domain;
  return {};
}

AmbientNoisesDescriptionPtr WorldClient::currentAmbientNoises() const {
  if (!inWorld())
    return {};

  Vec2I pos = environmentBiomeTrackPosition();
  return m_worldTemplate->ambientNoises(pos[0], pos[1]);
}

WeatherNoisesDescriptionPtr WorldClient::currentWeatherNoises() const {
  if (!inWorld())
    return {};

  if (currentWeatherDomain() != m_weatherDomain)
    return {};

  auto trackOptions = m_weather.weatherTrackOptions();
  if (trackOptions.empty())
    return {};
  else
    return make_shared<WeatherNoisesDescription>(std::move(trackOptions));
}

AmbientNoisesDescriptionPtr WorldClient::currentMusicTrack() const {
  if (!inWorld())
    return {};

  Vec2I pos = environmentBiomeTrackPosition();
  return m_worldTemplate->musicTrack(pos[0], pos[1]);
}

AmbientNoisesDescriptionPtr WorldClient::currentAltMusicTrack() const {
  if (!inWorld())
    return {};

  return m_altMusicTrackDescription;
}

void WorldClient::playAltMusic(StringList const& newTracks, float fadeTime, int loops) {
  auto newTrackGroup = AmbientTrackGroup(newTracks);
  m_altMusicTrackDescription = make_shared<AmbientNoisesDescription>(AmbientTrackGroup(newTracks), AmbientTrackGroup(), loops);
  if (!m_altMusicActive) {
    m_musicTrack.setVolume(0.0, 0.0, fadeTime);
    m_altMusicTrack.setVolume(1.0, 0.0, fadeTime);
    m_altMusicActive = true;
  }
}

void WorldClient::stopAltMusic(float fadeTime) {
  if (m_altMusicActive) {
    m_musicTrack.setVolume(1.0, 0.0, fadeTime);
    m_altMusicTrack.setVolume(0.0, 0.0, fadeTime);
    m_altMusicActive = false;
  }
}

BiomeConstPtr WorldClient::mainEnvironmentBiome() const {
  if (!inWorld())
    return {};

  Vec2I pos = environmentBiomeTrackPosition();
  return m_worldTemplate->environmentBiome(pos[0], pos[1]);
}

bool WorldClient::readNetTile(Vec2I const& pos, NetTile const& netTile, bool updateCollision) {
  ClientTile* tile = m_tileArray->modifyTile(pos);
  if (!tile)
    return false;

  if (!m_predictedTiles.empty()) {
    auto findPrediction = m_predictedTiles.find(pos);
    if (findPrediction != m_predictedTiles.end()) {
      auto& p = findPrediction->second;

      if (p.collision && *p.collision == netTile.collision)
        p.collision.reset();
      if (p.foreground && (*p.foreground == StructureMaterialId || *p.foreground == netTile.foreground))
        p.foreground.reset();
      if (p.foregroundMod && *p.foregroundMod == netTile.foregroundMod)
        p.foregroundMod.reset();
      if (p.foregroundHueShift && *p.foregroundHueShift == netTile.foregroundHueShift)
        p.foregroundHueShift.reset();
      if (p.foregroundModHueShift && *p.foregroundModHueShift == netTile.foregroundModHueShift)
        p.foregroundModHueShift.reset();

      if (p.background && *p.background == netTile.background)
        p.background.reset();
      if (p.backgroundMod && *p.backgroundMod == netTile.backgroundMod)
        p.backgroundMod.reset();
      if (p.backgroundHueShift && *p.backgroundHueShift == netTile.backgroundHueShift)
        p.backgroundHueShift.reset();
      if (p.backgroundModHueShift && *p.backgroundModHueShift == netTile.backgroundModHueShift)
        p.backgroundModHueShift.reset();

      if (!p)
        m_predictedTiles.erase(findPrediction);
    }
  }

  tile->background = netTile.background;
  tile->backgroundHueShift = netTile.backgroundHueShift;
  tile->backgroundColorVariant = netTile.backgroundColorVariant;
  tile->backgroundMod = netTile.backgroundMod;
  tile->backgroundModHueShift = netTile.backgroundModHueShift;
  tile->foreground = netTile.foreground;
  tile->foregroundHueShift = netTile.foregroundHueShift;
  tile->foregroundColorVariant = netTile.foregroundColorVariant;
  tile->foregroundMod = netTile.foregroundMod;
  tile->foregroundModHueShift = netTile.foregroundModHueShift;
  tile->collision = netTile.collision;
  tile->blockBiomeIndex = netTile.blockBiomeIndex;
  tile->environmentBiomeIndex = netTile.environmentBiomeIndex;
  tile->liquid = netTile.liquid.liquidLevel();
  tile->dungeonId = netTile.dungeonId;

  auto materialDatabase = Root::singleton().materialDatabase();
  tile->backgroundLightTransparent = materialDatabase->backgroundLightTransparent(tile->background);
  tile->foregroundLightTransparent =
      materialDatabase->foregroundLightTransparent(tile->foreground) && tile->collision != CollisionKind::Dynamic;

  if (updateCollision)
    dirtyCollision(RectI::withSize(pos, {1, 1}));

  return true;
}

void WorldClient::dirtyCollision(RectI const& region) {
  if (!inWorld())
    return;

  auto dirtyRegion = region.padded(CollisionGenerator::BlockInfluenceRadius);
  for (int x = dirtyRegion.xMin(); x < dirtyRegion.xMax(); ++x) {
    for (int y = dirtyRegion.yMin(); y < dirtyRegion.yMax(); ++y) {
      if (auto tile = m_tileArray->modifyTile({x, y}))
        tile->collisionCacheDirty = true;
    }
  }
}

void WorldClient::freshenCollision(RectI const& region) {
  if (!inWorld())
    return;

  RectI freshenRegion = RectI::null();
  for (int x = region.xMin(); x < region.xMax(); ++x) {
    for (int y = region.yMin(); y < region.yMax(); ++y) {
      if (auto tile = m_tileArray->modifyTile({x, y})) {
        if (tile->collisionCacheDirty)
          freshenRegion.combine(RectI(x, y, x + 1, y + 1));
      }
    }
  }

  if (!freshenRegion.isNull()) {
    for (int x = freshenRegion.xMin(); x < freshenRegion.xMax(); ++x) {
      for (int y = freshenRegion.yMin(); y < freshenRegion.yMax(); ++y) {
        if (auto tile = m_tileArray->modifyTile({x, y})) {
          tile->collisionCacheDirty = false;
          tile->collisionCache.clear();
        }
      }
    }

    for (auto& collisionBlock : m_collisionGenerator.getBlocks(freshenRegion)) {
      if (auto tile = m_tileArray->modifyTile(collisionBlock.space))
        tile->collisionCache.append(std::move(collisionBlock));
    }
  }
}

float WorldClient::lightLevel(Vec2F const& pos) const {
  if (!inWorld())
    return 0.0f;
  return WorldImpl::lightLevel(m_tileArray, m_entityMap, m_geometry, m_worldTemplate, m_sky, m_lightIntensityCalculator, pos);
}

bool WorldClient::breathable(Vec2F const& pos) const {
  if (!inWorld())
    return true;

  return WorldImpl::breathable(this, m_tileArray, m_dungeonIdBreathable, m_worldTemplate, pos);
}

float WorldClient::threatLevel() const {
  if (!inWorld())
    return 0.0f;
  return m_worldTemplate->threatLevel();
}

StringList WorldClient::environmentStatusEffects(Vec2F const& pos) const {
  if (!inWorld())
    return {};

  return m_worldTemplate->environmentStatusEffects(floor(pos[0]), floor(pos[1]));
}

StringList WorldClient::weatherStatusEffects(Vec2F const& pos) const {
  if (!inWorld())
    return {};

  if (!m_weather.statusEffects().empty()) {
     if (exposedToWeather(pos))
      return m_weather.statusEffects();
  }

  return {};
}

bool WorldClient::exposedToWeather(Vec2F const& pos) const {
  if (!inWorld())
    return false;

  auto layer = m_worldTemplate->weatherLayerAt(Vec2I::floor(pos));
  auto domain = layer && layer->domain ? m_worldTemplate->weatherDomain(*layer->domain) : nullptr;
  if (domain && layer->domain == m_weatherDomain && pos[1] > domain->effectsMinHeight
      && liquidLevel(Vec2I::floor(pos)).liquid == EmptyLiquidId) {
    auto assets = Root::singleton().assets();
    float weatherRayCheckDistance = assets->json("/weather.config:weatherRayCheckDistance").toFloat();
    float weatherRayCheckWindInfluence = assets->json("/weather.config:weatherRayCheckWindInfluence").toFloat();

    auto offset = Vec2F(-m_weather.wind() * weatherRayCheckWindInfluence, weatherRayCheckDistance).normalized() * weatherRayCheckDistance;

    return !lineCollision({pos, pos + offset});
  }

  return false;
}

Maybe<String> WorldClient::activeWeather(Vec2F const& /*pos*/) const {
  if (!inWorld())
    return {};
  return m_weather.activeWeather();
}

bool WorldClient::isUnderground(Vec2F const& pos) const {
  if (!inWorld())
    return true;
  return m_worldTemplate->undergroundLevel() >= pos[1];
}

bool WorldClient::disableDeathDrops() const {
  if (const auto& parameters = m_worldTemplate->worldParameters())
    return parameters->disableDeathDrops;
  return false;
}

List<PhysicsForceRegion> WorldClient::forceRegions() const {
  return m_forceRegions;
}

Json WorldClient::getProperty(String const& propertyName, Json const& def) const {
  if (!inWorld())
    return {};

  return m_worldProperties.value(propertyName, def);
}

void WorldClient::setProperty(String const& propertyName, Json const& property) {
  if (!inWorld())
    return;

  if (m_worldProperties[propertyName] == property)
    return;

  m_outgoingPackets.append(make_shared<UpdateWorldPropertiesPacket>(JsonObject{{propertyName, property}}));
}

bool WorldClient::playerCanReachEntity(EntityId entityId, bool preferInteractive) const {
  return (entityId == m_mainPlayer->entityId()) || m_mainPlayer->isAdmin()
    || canReachEntity(m_mainPlayer->position(), m_mainPlayer->interactRadius(), entityId, preferInteractive);
}

void WorldClient::disconnectAllWires(Vec2I wireEntityPosition, WireNode const& node) {
  m_outgoingPackets.append(make_shared<DisconnectAllWiresPacket>(wireEntityPosition, node));
}

void WorldClient::wire(Vec2I const& outputPosition, size_t outputIndex, Vec2I const& inputPosition, size_t inputIndex) {
  WireConnection output = {outputPosition, outputIndex};
  WireConnection input = {inputPosition, inputIndex};
  connectWire(output, input);
}

void WorldClient::connectWire(WireConnection const& output, WireConnection const& input) {
  m_outgoingPackets.append(make_shared<ConnectWirePacket>(output, input));
}

bool WorldClient::sendSecretBroadcast(StringView broadcast, bool raw, bool compress) {
  if (!inWorld() || !m_mainPlayer || !m_mainPlayer->getSecretPropertyView(SECRET_BROADCAST_PUBLIC_KEY))
    return false;

  auto signature = Curve25519::sign((void*)broadcast.utf8Ptr(), broadcast.utf8Size());

  auto damageNotification = make_shared<DamageNotificationPacket>();
  auto& remDmg = damageNotification->remoteDamageNotification;
  auto& dmg = remDmg.damageNotification;

  dmg.targetEntityId = dmg.sourceEntityId = remDmg.sourceEntityId = m_mainPlayer->entityId();
  dmg.damageDealt = dmg.healthLost = 0.0f;
  dmg.hitType = HitType::Hit;
  dmg.damageSourceKind = "nodamage";
  dmg.targetMaterialKind = raw ? broadcast : strf("{}{}{}", SECRET_BROADCAST_PREFIX, StringView((char*)&signature, sizeof(signature)), broadcast);
  dmg.position = m_mainPlayer->position();

  if (!compress)
    damageNotification->setCompressionMode(PacketCompressionMode::Disabled);

  m_outgoingPackets.emplace_back(std::move(damageNotification));
  return true;
}

bool WorldClient::handleSecretBroadcast(PlayerPtr player, StringView broadcast) {
  if (m_broadcastCallback)
    return m_broadcastCallback(player, broadcast);
  else
    return false;
}


void WorldClient::ClientRenderCallback::addDrawable(Drawable drawable, EntityRenderLayer renderLayer) {
  drawables[renderLayer].append(std::move(drawable));
}

void WorldClient::ClientRenderCallback::addLightSource(LightSource lightSource) {
  lightSources.append(std::move(lightSource));
}

void WorldClient::ClientRenderCallback::addParticle(Particle particle) {
  particles.append(std::move(particle));
}

void WorldClient::ClientRenderCallback::addAudio(AudioInstancePtr audio) {
  audios.append(std::move(audio));
}

void WorldClient::ClientRenderCallback::addTilePreview(PreviewTile preview) {
  previewTiles.append(std::move(preview));
}

void WorldClient::ClientRenderCallback::addOverheadBar(OverheadBar bar) {
  overheadBars.append(std::move(bar));
}

double WorldClient::epochTime() const {
  if (!inWorld())
    return 0;
  return m_sky->epochTime();
}

uint32_t WorldClient::day() const {
  if (!inWorld())
    return 0;
  return m_sky->day();
}

float WorldClient::dayLength() const {
  if (!inWorld())
    return 0;
  return m_sky->dayLength();
}

float WorldClient::timeOfDay() const {
  if (!inWorld())
    return 0;
  return m_sky->timeOfDay();
}

LuaRootPtr WorldClient::luaRoot() {
  return m_luaRoot;
}

StringMap<LuaCallbacks> WorldClient::luaThreadCallbacks() const {
  return m_luaThreadCallbacks;
}

bool WorldClient::connectionHasPermission(ConnectionId /*connection*/, WorldPermissionType permission) const {
  if (!m_headless)
    if (m_mainPlayer->isAdmin()) {
      return true;
    }
  if (m_permissions.build)
    return true;
  if (!m_permissions.interact)
    return false;
  if (permission == WorldPermissionType::Containers) {
    return m_permissions.containers;
  } else {
    return permission == WorldPermissionType::Interact;
  }
}

bool WorldClient::pullRequestedDestroy() {
  auto out = m_requestedDestroy;
  m_requestedDestroy = false;
  return out;
}

void WorldClient::requestDestroy() {
  m_expiryTimer.reset();
  m_requestedDestroy = true;
}

RpcPromise<Vec2F> WorldClient::findUniqueEntity(String const& uniqueId) {
  if (!inWorld())
    return RpcPromise<Vec2F>::createFailed("Not currently in a world");

  if (auto entity = m_entityMap->uniqueEntity(uniqueId))
    return RpcPromise<Vec2F>::createFulfilled(entity->position());

  auto pair = RpcPromise<Vec2F>::createPair();
  auto& rpcPromises = m_findUniqueEntityResponses[uniqueId];
  if (rpcPromises.empty())
    m_outgoingPackets.append(make_shared<FindUniqueEntityPacket>(uniqueId));
  rpcPromises.append(pair.second);

  return pair.first;
}

RpcPromise<Json> WorldClient::sendEntityMessage(Variant<EntityId, String> const& entityId, String const& message, JsonArray const& args) {
  if (!inWorld())
    return RpcPromise<Json>::createFailed("Not currently in a world");

  EntityPtr entity;
  if (entityId.is<EntityId>())
    entity = m_entityMap->entity(entityId.get<EntityId>());
  else
    entity = m_entityMap->uniqueEntity(entityId.get<String>());

  // Only fail with "unknown entity" if we know this entity should exist on the
  // client, because it's entity id indicates it is master here.
  if (entityId.is<EntityId>() && !entity && m_clientId == connectionForEntity(entityId.get<EntityId>())) {
    return RpcPromise<Json>::createFailed("Unknown entity");
  } else if (entity && entity->isMaster()) {
    if (auto resp = entity->receiveMessage(*m_clientId, message, args)) {
      if (resp->is<Json>())
        return RpcPromise<Json>::createFulfilled(resp->get<Json>());
      else
        return resp->get<RpcPromise<Json>>();
    } else
      return RpcPromise<Json>::createFailed("Message not handled by entity");
  } else {
    auto pair = RpcPromise<Json>::createPair();
    Uuid uuid;
    m_entityMessageResponses[uuid] = pair.second;
    m_outgoingPackets.append(make_shared<EntityMessagePacket>(entityId, message, args, uuid));
    return pair.first;
  }
}

List<ChatAction> WorldClient::pullPendingChatActions() {
  List<ChatAction> result;
  if (m_entityMap) {
    for (auto const& entity : m_entityMap->all<ChattyEntity>())
      result.appendAll(entity->pullPendingChatActions());
  }
  return result;
}

WorldStructure const& WorldClient::centralStructure() const {
  return m_centralStructure;
}

bool WorldClient::DamageNumberKey::operator<(DamageNumberKey const& other) const {
  return tie(sourceEntityId, targetEntityId, damageNumberParticleKind)
      < tie(other.sourceEntityId, other.targetEntityId, other.damageNumberParticleKind);
}

void WorldClient::renderCollisionDebug() {
  RectI clientWindow = m_clientState.window();
  if (clientWindow.isEmpty())
    return;

  auto logPoly = [](PolyF poly, Vec2F position, float r, float g, float b) {
    poly.translate(position);
    SpatialLogger::logPoly("world", poly, {floatToByte(r, true), floatToByte(g, true), floatToByte(b, true), 255});
  };

  forEachCollisionBlock(clientWindow, [&](auto const& block) {
      logPoly(block.poly, Vec2F{}, 1.0f, 0.0f, 0.0f);
    });

  for (auto const& object : query<TileEntity>(RectF(clientWindow))) {
    for (auto const& space : object->spaces())
      logPoly(PolyF(RectF(Vec2F(space), Vec2F(space) + Vec2F(1, 1))), Vec2F(object->tilePosition()), 0., 1., 0.);
  }

  for (auto const& physics : query<PhysicsEntity>(RectF(clientWindow))) {
    for (auto const& forceRegion : physics->forceRegions()) {
      if (auto dfr = forceRegion.ptr<DirectionalForceRegion>())
        logPoly(dfr->region, {}, 1.0f, 1.0f, 0.0f);
      else if (auto rfr = forceRegion.ptr<RadialForceRegion>())
        logPoly(PolyF(rfr->boundBox()), {}, 0.0f, 1.0f, 1.0f);
    }

    for (size_t i = 0; i < physics->movingCollisionCount(); ++i) {
      if (auto pmc = physics->movingCollision(i)) {
        logPoly(pmc->collision, pmc->position, 1.0f, 1.0f, 1.0f);
      }
    }
  }
}

void WorldClient::informTilePrediction(Vec2I const& pos, TileModification const& modification) {
  auto now = Time::monotonicMilliseconds();
  auto& p = m_predictedTiles[pos];
  p.time = now;
  if (auto placeMaterial = modification.ptr<PlaceMaterial>()) {
    if (placeMaterial->layer == TileLayer::Foreground) {
      auto materialDatabase = Root::singleton().materialDatabase();
      if (!materialDatabase->isCascadingFallingMaterial(placeMaterial->material)
       && !materialDatabase->         isFallingMaterial(placeMaterial->material)) {
        p.foreground = placeMaterial->material;
        p.foregroundHueShift = placeMaterial->materialHueShift;
      }
      else
        p.foreground = StructureMaterialId;
      if (placeMaterial->collisionOverride != TileCollisionOverride::None)
        p.collision = collisionKindFromOverride(placeMaterial->collisionOverride);
      else
        p.collision = materialDatabase->materialCollisionKind(placeMaterial->material);
      dirtyCollision(RectI::withSize(pos, { 1, 1 }));
    } else {
      p.background = placeMaterial->material;
      p.backgroundHueShift = placeMaterial->materialHueShift;
    }
  }
  else if (auto placeMod = modification.ptr<PlaceMod>()) {
    if (placeMod->layer == TileLayer::Foreground)
      p.foregroundMod = placeMod->mod;
    else
      p.backgroundMod = placeMod->mod;
  }
  else if (auto placeColor = modification.ptr<PlaceMaterialColor>()) {
    if (placeColor->layer == TileLayer::Foreground)
      p.foregroundColorVariant = placeColor->color;
    else
      p.backgroundColorVariant = placeColor->color;
  }
  else if (auto placeLiquid = modification.ptr<PlaceLiquid>()) {
    if (!p.liquid || p.liquid->liquid != placeLiquid->liquid)
      p.liquid = LiquidLevel(placeLiquid->liquid, placeLiquid->liquidLevel);
    else
      p.liquid->level += placeLiquid->liquidLevel;
  }
}

void WorldClient::setupForceRegions() {
  m_forceRegions.clear();

  if (!currentTemplate() || !currentTemplate()->worldParameters())
    return;

  auto forceRegionType = currentTemplate()->worldParameters()->worldEdgeForceRegions;

  if (forceRegionType == WorldEdgeForceRegionType::None)
    return;

  bool addTopRegion = forceRegionType == WorldEdgeForceRegionType::Top || forceRegionType == WorldEdgeForceRegionType::TopAndBottom;
  bool addBottomRegion = forceRegionType == WorldEdgeForceRegionType::Bottom || forceRegionType == WorldEdgeForceRegionType::TopAndBottom;

  auto worldServerConfig = Root::singleton().assets()->json("/worldserver.config");

  auto regionHeight = worldServerConfig.getFloat("worldEdgeForceRegionHeight");
  auto regionForce = worldServerConfig.getFloat("worldEdgeForceRegionForce");
  auto regionVelocity = worldServerConfig.getFloat("worldEdgeForceRegionVelocity");
  auto regionCategoryFilter = PhysicsCategoryFilter::whitelist({"player", "monster", "npc", "vehicle"});
  auto worldSize = Vec2F(currentTemplate()->size());

  if (addTopRegion) {
    auto topForceRegion = GradientForceRegion();
    topForceRegion.region = PolyF({
        {0, worldSize[1] - regionHeight},
        {worldSize[0], worldSize[1] - regionHeight},
        (worldSize),
        {0, worldSize[1]}});
    topForceRegion.gradient = Line2F({0, worldSize[1]}, {0, worldSize[1] - regionHeight});
    topForceRegion.baseTargetVelocity = regionVelocity;
    topForceRegion.baseControlForce = regionForce;
    topForceRegion.categoryFilter = regionCategoryFilter;
    m_forceRegions.append(topForceRegion);
  }

  if (addBottomRegion) {
    auto bottomForceRegion = GradientForceRegion();
    bottomForceRegion.region = PolyF({
        {0, 0},
        {worldSize[0], 0},
        {worldSize[0], regionHeight},
        {0, regionHeight}});
    bottomForceRegion.gradient = Line2F({0, 0}, {0, regionHeight});
    bottomForceRegion.baseTargetVelocity = regionVelocity;
    bottomForceRegion.baseControlForce = regionForce;
    bottomForceRegion.categoryFilter = regionCategoryFilter;
    m_forceRegions.append(bottomForceRegion);
  }
}

bool WorldClient::shouldExpire() {
  if (inWorld()) {
    return false;
  }

  return m_expiryTimer.ready();
}

}
