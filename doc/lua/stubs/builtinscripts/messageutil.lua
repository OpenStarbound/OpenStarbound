---@meta
--- Use this module to simplify handling of messages, especially when you only care about local messages.
---require("/scripts/messageutil.lua")

--- Simple utility functions for handling messages
---@param fun(messageName: string, isLocal: boolean, ...): any
---@return fun fun(...): any
function simpleHandler(fun) end

--- A message handler that only calls the given function if the message is local.
---@param fun(messageName: string, isLocal: boolean, ...): any
---@return fun fun(...): any
function localHandler(fun) end


---@class PromiseKeeper
---A utility class for keeping track of promises and their callbacks.
PromiseKeeper = {}

---@return PromiseKeeper
function PromiseKeeper.new() end

--- Add a promise to the keeper, with optional callbacks for success and error.
---@param promise RpcPromise<any>
---@param onSuccess fun(result: any)|nil
---@param onError fun(error: any)|nil
function PromiseKeeper:add(promise, onSuccess, onError) end

--- Check if there are any promises being tracked.
--- @return boolean
function PromiseKeeper:empty() end

--- Update the keeper, removing finished promises and calling their callbacks.
function PromiseKeeper:update() end

--- A global instance of the PromiseKeeper class.
promises = PromiseKeeper.new()
