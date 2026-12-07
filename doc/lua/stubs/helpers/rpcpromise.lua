---@meta

--- RpcPromise represents an asynchronous operation that will complete with a result
---@class RpcPromise<T>
RpcPromise = {}

--- Returns `true` if the operation has completed (successfully or with an error)
---@return boolean
function RpcPromise:finished() end

--- Returns `true` if the operation completed successfully
---@return boolean
function RpcPromise:succeeded() end

--- Returns `true` if the operation failed
---@return boolean
function RpcPromise:failed() end

--- Returns the result of the operation if it succeeded, or `nil` if not finished or failed
---@return T?
function RpcPromise:result() end

--- Returns the error message if the operation failed, or `nil` if not failed
---@return string|nil
function RpcPromise:error() end


--- RpcThreadPromise is the thread-safe variant of RpcPromise, returned by messages sent between threads and worlds (threads.sendMessage, thread.sendParentMessage, universe.sendWorldMessage, universe.sendSubWorldMessage). It has no `failed` method.
---@class RpcThreadPromise<T>
RpcThreadPromise = {}

--- Returns `true` if the operation has completed (successfully or with an error)
---@return boolean
function RpcThreadPromise:finished() end

--- Returns `true` if the operation completed successfully
---@return boolean
function RpcThreadPromise:succeeded() end

--- Returns the result of the operation if it succeeded, or `nil` if not finished or failed
---@return T?
function RpcThreadPromise:result() end

--- Returns the error message if the operation failed, or `nil` if not failed
---@return string|nil
function RpcThreadPromise:error() end
