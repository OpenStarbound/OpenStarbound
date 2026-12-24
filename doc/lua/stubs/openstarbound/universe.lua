---@meta

--- universe API
---@class OpenStarboundUniverse
universe = {}

--- Returns the UUID for the given client connection, or `nil` if the client is unknown. ---
---@param clientId ConnectionId
---@return string?
function universe.uuidForClient(clientId) end

--- Returns a list of all currently connected client IDs. ---
---@return ConnectionId[]
function universe.clientIds() end

--- Returns the number of connected clients. ---
---@return number
function universe.numberOfClients() end

--- Returns whether the specified client ID is currently connected. ---
---@param clientId ConnectionId
---@return boolean
function universe.isConnectedClient(clientId) end

--- Returns the nickname associated with the client. ---
---@param clientId ConnectionId
---@return string
function universe.clientNick(clientId) end

--- Returns the client ID for the supplied nickname if that player is connected. ---
---@param nick string
---@return ConnectionId?
function universe.findNick(nick) end

--- Sends a server broadcast message to every connected client. ---
---@param message string
---@return void
function universe.adminBroadcast(message) end

--- Sends a direct whisper to the specified client. ---
---@param clientId ConnectionId
---@param message string
---@return void
function universe.adminWhisper(clientId, message) end

--- Returns `true` if the client is flagged as a server administrator. ---
---@param clientId ConnectionId
---@return boolean
function universe.isAdmin(clientId) end

--- Returns whether the client currently has PVP enabled. ---
---@param clientId ConnectionId
---@return boolean
function universe.isPvp(clientId) end

--- Sets or clears the PVP flag for the client. When `enabled` is omitted the flag defaults to `true`. ---
---@param clientId ConnectionId
---@param enabled boolean
---@return void
function universe.setPvp(clientId, enabled) end

--- Returns `true` if the world identified by the string world ID is currently loaded on the server. ---
---@param worldId string
---@return boolean
function universe.isWorldActive(worldId) end

--- Returns a list of world IDs for every active world. ---
---@return string[]
function universe.activeWorlds() end
--- Queues a remote message to the specified world. `messageName` is dispatched to scripts running in that world and any additional arguments are forwarded as JSON values. ---
---@param worldId string
---@param messageName string
---@param ... JsonValue
---@return RpcThreadPromise<JsonValue>
function universe.sendWorldMessage(worldId, messageName, ...) end

--- Sends a raw network packet to the specified client. See `world.sendPacket` for details on constructing packet payloads. ---
---@param clientId ConnectionId
---@param packetType string
---@param packetData JsonValue
---@return boolean
function universe.sendPacket(clientId, packetType, packetData) end

--- Returns the world ID for the world that the client currently occupies. ---
---@param clientId ConnectionId
---@return string
function universe.clientWorld(clientId) end

--- Disconnects the client, optionally providing a disconnect reason. ---
---@param clientId ConnectionId
---@param reason string
---@return void
function universe.disconnectClient(clientId, reason) end

--- Bans a client by connection ID. The `banIp` and `banUuid` parameters control which identifiers are recorded; `timeout` (in seconds) performs a temporary ban when provided.
---@param clientId ConnectionId
---@param reason string
---@param banIp boolean
---@param banUuid boolean
---@param timeout number
---@return void
function universe.banClient(clientId, reason, banIp, banUuid, timeout) end

--- Calls a function on the given script context on the client's main world.
---@param contextName string
---@param functionName string
---@param ... LuaValue
---@return LuaValue?
function universe.callMainWorldScriptContext(contextName, functionName, ...) end

--- Calls a function on the given universe client script context. ---
---@param contextName string
---@param functionName string
---@param ... LuaValue
---@return LuaValue?
function universe.callScriptContext(contextName, functionName, ...) end

--- Returns the OpenProtocolVersion used for networking with the client. ---
---@param clientId ConnectionId
---@return number
function universe.clientOpenProtocolVersion(clientId) end

--- Returns the client uuid. This is the uuid of the player the client joined with, which is the uuid present in client custom world IDs and the client's shipworld ID. Throws an error if the client is not connected. ---
---@return string
function universe.clientUuid() end

--- Creates a new client custom world with the given name from the given template. Its world ID will be `ClientCustomWorld:<client uuid>:<name>`, and it will be stored under the client's `universeclient/<name>.world`. ---
---@param name string
---@param templateData JsonValue
function universe.createClientCustomWorld(name, templateData) end

--- Creates a new client custom world with the given name from the given config. This config functions similarly to instance world configs. Otherwise, functionally similar to `universe.createClientCustomWorld`. ---
---@param name string
---@param worldConfig JsonValue
function universe.createClientCustomWorldFromConfig(name, worldConfig) end

--- Creates a new custom world with the given name from the given template. Its world ID will be `CustomWorld:<name>`, and it will be stored under the server's `universe/custom_<name>.world`. ---
---@param name string
---@param templateData JsonValue
function universe.createCustomWorld(name, templateData) end

--- Creates a new custom world with the given name from the given config. This config functions similarly to instance world configs. Otherwise, functionally similar to `universe.createCustomWorld`. --- The following functions are available on all scripts on the client main thread. ---
---@param name string
---@param worldConfig JsonValue
function universe.createCustomWorldFromConfig(name, worldConfig) end

--- Loads the given world as a subworld if it is not loaded. Subworlds are client worlds that are considered headless. They do not render, they do not have a main player, and they do not have a screen. World script contexts are required to do anything with them. `clientPresenceMaster` entities are required to load anything in them. They automatically unload after a few seconds of no activity (no entities, no incoming messages). They function independently of the client main world, persisting even if the player warps elsewhere. Subworld master entities are considered different master to client main world entities. ---
---@param worldId string
function universe.loadSubWorld(worldId) end

--- Returns the server's current player count and maximum players. ---
---@return Vec2U
function universe.playerCount() end

--- Sends a message to the client's main world. The message is handled immediately, so the RpcPromise will immediately be finished once returned. ---
---@param messageName string
---@param ... JsonValue
---@return RpcPromise<JsonValue>
function universe.sendMainWorldMessage(messageName, ...) end

--- Loads the given world as a subworld if it is not loaded. If it is loaded, sends a message to the subworld on the given world. ---
---@param worldId string
---@param messageName string
---@param ... JsonValue
---@return RpcThreadPromise<JsonValue>
function universe.sendSubWorldMessage(worldId, messageName, ...) end

--- Returns the OpenProtocolVersion used for networking with the server. ---
---@return number
function universe.serverOpenProtocolVersion() end

--- Returns if a subworld is currently active or requested on the given world. ---
---@param worldId string
---@return boolean
function universe.subWorldActive(worldId) end

--- If a subworld is active on the given world, unloads it. ---
---@param worldId string
function universe.unloadSubWorld(worldId) end

--- Warps a client to a given world. `action` is a warp action string, for example `"InstanceWorld:outpost"` or `"Player:<uuid>"`. ---
---@param clientId ConnectionId
---@param action string
---@param deploy? boolean
function universe.warpClient(clientId, action, deploy) end
