---@meta

--- world API
---@class OpenStarboundWorld
world = {}

--- Returns whether the script is running on the server or client. ---
---@return boolean
function world.isServer() end

--- Returns whether the script is running on the server or client. ---
---@return boolean
function world.isClient() end

--- Attempts a wire connection between the two objects positioned at `outputPosition` and `inputPosition`. The `outputIndex` and `inputIndex` parameters specify which output and input nodes to connect. --- The following additional world bindings are available only for scripts running on the client. ---
---@param outputPosition Vec2I
---@param outputIndex number
---@param inputPosition Vec2I
---@param inputIndex number
---@return void
function world.wire(outputPosition, outputIndex, inputPosition, inputIndex) end

--- Returns the entity ID of the player hosting the world. ---
---@return entityId
function world.mainPlayer() end

--- Returns the current cursor aim position of the specified entity. ---
---@param entityId entityId
---@return Vec2F
function world.entityAimPosition(entityId) end

--- Returns whether any players are in the world. --- The following additional world bindings are available only for scripts running on the server. ---
---@return boolean
function world.inWorld() end

--- Sets the amount of time to persist a ephemeral world when it is inactive. ---
---@param expiryTime number
---@return void
function world.setExpiryTime(expiryTime) end

--- Returns a `string` representation of the world's id. ---
---@return string
function world.id() end
--- Calls a function in the specified world script context. Available on both the client and the server. ---
---@param contextName string
---@param functionName string
---@param ... LuaValue
---@return LuaValue?
function world.callScriptContext(contextName, functionName, ...) end

--- Sends a raw network packet to the specified client that is currently connected to this world. The `packetType` must be the name of a known packet in `Star::PacketTypeNames` (for example `"EntityInteractResult"`) and `packetData` must contain the JSON representation expected by `Star::createPacket` for that packet. Returns `true` when the packet is queued successfully. ---
---@param clientId ConnectionId
---@param packetType string
---@param packetData JsonValue
---@return boolean
function world.sendPacket(clientId, packetType, packetData) end

--- Attempts to replace existing materials with the specified material in the specified positions and layer. Positions with no preexisting material will be skipped. Returns `true` if the placement succeeds and `false` otherwise. ---
---@param positions Vec2I[]
---@param layerName string
---@param materialName string
---@param hueShift number
---@param enableDrops boolean
---@return boolean
function world.replaceMaterials(positions, layerName, materialName, hueShift, enableDrops) end

--- Identical to world.replaceMaterials but applies to tiles in a circular radius around the specified center point.
---@param center Vec2F
---@param radius number
---@param layerName string
---@param materialName string
---@param hueShift number
---@param enableDrops boolean
---@return boolean
function world.replaceMaterialArea(center, radius, layerName, materialName, hueShift, enableDrops) end

--- Returns a json object containing configuration values for the biome generated at the given position, or `nil` if there is none. ---
---@param position Vec2I
---@return JsonValue
function world.biomeAt(position) end

--- Returns a json object containing information about the position in the world's template. ---
---@param position Vec2I
---@return JsonValue
function world.blockInfoAt(position) end

--- Queries the entire world for entities. Takes the same options as entity queries, but should be more efficient especially on very large worlds. For server worlds, this returns every entity on the world with the given criteria, or every entity if none are provided. For client worlds, this returns every entity that is loaded and known to the client. ---
---@param options? table
-- -@return EntityId[]
---@return EntityId[]
function world.entities(options) end

--- Returns the entity with the given id as a userdata, or `nil` if it does not exist. This has some additional methods that can be used to acquire data from the entity that cannot be obtained otherwise. Clean this up properly when the entity no longer exists or is no longer being used. Besides the client main player, Entity instances are not reused. Holding an Entity instance in Lua will keep the entity present in memory even after its destruction. ---
---@param entityId EntityId
---@return Entity?
function world.entity(entityId) end

--- Returns data on the nametag of the specified entity, or `nil` if the entity has no nametag. ---
---@param entityId EntityId
---@return JsonValue?
function world.entityNametag(entityId) end

--- Returns the amount of time an ephemeral world persists when it is inactive. ---
---@return number
function world.expiryTime() end

--- Returns `true` if the client world is a subworld. ---
---@return boolean
function world.headless() end

--- Returns the client's latency to the server, in milliseconds. ---
---@return number
function world.latency() end

--- Returns the amount of lounge anchors on the specified entity, or `nil` if it is not a loungeable entity. ---
---@param entityId EntityId
---@return number?
function world.loungeableAnchorCount(entityId) end

--- Returns every entity lounging in the specified loungeable entity, optionally only in the specified anchor, or `nil` if it is not a loungeable entity. ---
---@param entityId EntityId
---@param anchorIndex? number
---@return EntityId[]?
function world.loungingEntities(entityId, anchorIndex) end

--- Asks the server to resend the specified entity to this client. ---
---@param entityId EntityId
function world.resendEntity(entityId) end

--- Replaces the world template with the given one. Available on both the client and the server. ---
---@param worldTemplate JsonValue
function world.setTemplate(worldTemplate) end

--- Returns the current world's subworld id. If the world is not a subworld, this is 0. This is the same number visible in the `/debug` log map. ---
---@return number
function world.subWorldId() end

--- Returns the world template as json. Available on both the client and the server. ---
---@return JsonValue
function world.template() end

--- If this is a subworld, requests to unload it. Throws an error on non-headless worlds. --- The following additional world bindings are available only for scripts running on the server. ---
function world.unload() end
