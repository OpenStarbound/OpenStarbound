---@meta
--- Use this module to simplify handling of messages, especially when you only care about local messages.
--- require("/scripts/messageutil.lua")

--- Wraps a callback so it receives only the message payload.
---@param callback fun(...: JsonValue): JsonValue
---@return fun(messageName: string, isLocal: boolean, ...: JsonValue): JsonValue
function simpleHandler(callback) end

--- Wraps a callback so it receives the payload only for local messages.
---@param callback fun(...: JsonValue): JsonValue
---@return fun(messageName: string, isLocal: boolean, ...: JsonValue): JsonValue
function localHandler(callback) end

---@class PromiseKeeper
--- A utility class for keeping track of promises and their callbacks.
PromiseKeeper = {}

---@return PromiseKeeper
function PromiseKeeper.new() end

--- Add a promise to the keeper, with optional callbacks for success and error.
---@param promise   RpcPromise<JsonValue>
---@param onSuccess fun(result: JsonValue) | nil
---@param onError   fun(error: string) | nil
function PromiseKeeper:add(promise, onSuccess, onError) end

--- Check if there are any promises being tracked.
---@return boolean
function PromiseKeeper:empty() end

--- Update the keeper, removing finished promises and calling their callbacks.
function PromiseKeeper:update() end

--- A global instance of the PromiseKeeper class.
promises = PromiseKeeper.new()
