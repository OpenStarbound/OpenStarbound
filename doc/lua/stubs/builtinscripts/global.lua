---@meta

--- Global functions and variables

--- Creates an empty JSON array, or marks an existing table to be serialized as a JSON array.
---@overload fun(value?: nil): JsonValue[]
---@generic T: table
---@param value T
---@return T
function jarray(value) end

--- Creates an empty JSON object, or marks an existing table to be serialized as a JSON object.
---@overload fun(value?: nil): table<string, JsonValue>
---@generic T: table
---@param value T
---@return T
function jobject(value) end

--- Removes the entry at `key` from a JSON array or object, including any remembered JSON null value.
--- For a regular Lua table, this is equivalent to assigning `nil` at `key`.
---@param value table
---@param key any
---@return void
function jremove(value, key) end

--- Returns the size of a JSON array or object. For arrays this is the highest index, including holes; for objects it is the number of entries.
--- Regular Lua tables are measured by their number of entries.
---@param value table
---@return integer
function jsize(value) end

--- Resizes a JSON array or table to `size`, removing indexed entries beyond that size and preserving array length when expanded.
---@param value table
---@param size integer
---@return void
function jresize(value, size) end
