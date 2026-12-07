---@meta

---@class RandomSource
randomsource = {}


--- Reinitializes the random source, optionally using the specified seed.
---@param seed number
function randomsource:init(seed) end

--- Adds entropy to the random source, optionally using the specified seed.
---@param seed number
function randomsource:addEntropy(seed) end

--- Returns a random 32-bit number integer value.
---@return number
function randomsource:randu32() end

--- Returns a random 64-bit number integer value.
---@return number
function randomsource:randu64() end

--- Returns a random 32-bit signed integer value.
---@return number
function randomsource:randi32() end

--- Returns a random 64-bit signed integer value.
---@return number
function randomsource:randi64() end

--- Returns a random `number` value within the specified range, or between 0 and 1 if no range is specified.
---@param min number
---@param max number
---@return number
function randomsource:randf(min, max) end

--- Returns a random `double` value within the specified range, or between 0 and 1 if no range is specified.
---@param min number
---@param max number
---@return number
function randomsource:randf(min, max) end

--- Returns a random number integer value between minOrMax and max, or between 0 and minOrMax if no max is specified.
---@param minOrMax number
---@param max number
---@return number
function randomsource:randf(minOrMax, max) end

--- Returns a random signed integer value between minOrMax and max, or between 0 and minOrMax if no max is specified.
---@param min number
---@param max number
---@return number
function randomsource:randf(min, max) end

--- Returns a random `bool` value. ---
---@return boolean
function randomsource:randb() end

--- Returns a `number` value from the Perlin source using 1, 2, or 3 dimensions of input.
---@param x number
---@param y number
---@param z number
---@return number
function randomsource:get(x, y, z) end