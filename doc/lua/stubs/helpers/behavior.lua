---@meta

--- Behavior tree userdata, returned by `behavior.behavior`.

---@alias NodeParameterType "json"|"entity"|"position"|"vec2"|"number"|"bool"|"list"|"table"|"string"

--- The state of a loaded behavior tree. Throws an error when used after the behavior has been destroyed.
---@class BehaviorState
BehaviorState = {}

--- Runs the behavior tree for one tick. Returns `true` if the tree succeeded, `false` if it failed and `nil` if it is still running. ---
---@param dt number
---@return boolean?
function BehaviorState:run(dt) end

--- Resets the behavior tree to its initial state. ---
function BehaviorState:clear() end

--- Returns the blackboard of the behavior tree. ---
---@return Blackboard
function BehaviorState:blackboard() end

--- The blackboard of a behavior tree, holds the values that the behavior nodes read and write. Throws an error when used after the behavior has been destroyed.
---@class Blackboard
Blackboard = {}

--- Returns the value of the specified type stored under the key. ---
---@param type NodeParameterType
---@param key string
---@return JsonValue
function Blackboard:get(type, key) end

--- Stores the value of the specified type under the key. ---
---@param type NodeParameterType
---@param key string
---@param value JsonValue
function Blackboard:set(type, key, value) end

---@param key string
---@return EntityId?
function Blackboard:getEntity(key) end

---@param key string
---@return Vec2F?
function Blackboard:getPosition(key) end

---@param key string
---@return Vec2F?
function Blackboard:getVec2(key) end

---@param key string
---@return number?
function Blackboard:getNumber(key) end

---@param key string
---@return boolean?
function Blackboard:getBool(key) end

---@param key string
---@return table?
function Blackboard:getList(key) end

---@param key string
---@return table?
function Blackboard:getTable(key) end

---@param key string
---@return string?
function Blackboard:getString(key) end

---@param key string
---@param value EntityId?
function Blackboard:setEntity(key, value) end

---@param key string
---@param value Vec2F?
function Blackboard:setPosition(key, value) end

---@param key string
---@param value Vec2F?
function Blackboard:setVec2(key, value) end

---@param key string
---@param value number?
function Blackboard:setNumber(key, value) end

---@param key string
---@param value boolean?
function Blackboard:setBool(key, value) end

---@param key string
---@param value table?
function Blackboard:setList(key, value) end

---@param key string
---@param value table?
function Blackboard:setTable(key, value) end

---@param key string
---@param value string?
function Blackboard:setString(key, value) end
