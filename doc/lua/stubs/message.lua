---@meta

--- message API
---@class message
message = {}

--- Messages of the specified message type received by this script context will call the specified function. The first two arguments passed to the handler function will be the `string` messageName and a `bool` indicating whether the message is from a local entity, followed by any arguments sent with the message.
---@param messageName string
---@param handler LuaFunction
---@param ... any Additional arguments to pass to the handler function when it is called.
---@return void
function message.setHandler(messageName, handler) end

---@alias EntityMessageHandler fun(messageName: string, isLocal: boolean, ...):any
