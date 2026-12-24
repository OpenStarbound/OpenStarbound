---@meta
---@class Vec2
---Helper function for working with tables as 2 component vectors
---All functions operate on the given vector in-place
---Use this module to simplify working with Vec2F and Vec2I types, as well as tables with x and y keys.
---require("/scripts/vec2.lua")
vec2 = {}


---@param vector1 Vec2F|Vec2I
---@param vector2 Vec2F|Vec2I
---@return boolean
function vec2.eq(vector1, vector2) end

---@param vector Vec2F|Vec2I
---@return number
function vec2.mag(vector) end

---@param vector Vec2F|Vec2I
---@return Vec2F|Vec2I
function vec2.norm(vector) end

---@param vector Vec2F|Vec2I
---@param scalar_or_vector number|Vec2F|Vec2I
---@return Vec2F
function vec2.mul(vector, scalar_or_vector) end

---@param vector Vec2F|Vec2I
---@param scalar number
---@return Vec2F|Vec2I
function vec2.div(vector, scalar) end

---@param vector Vec2F|Vec2I
---@param scalar_or_vector number|Vec2F|Vec2I|Vec2U
---@return Vec2F
function vec2.add(vector, scalar_or_vector) end

---@param vector Vec2F|Vec2I
---@param scalar_or_vector number|Vec2F|Vec2I|Vec2U
---@return Vec2F
function vec2.sub(vector, scalar_or_vector) end

---@param vector Vec2F|Vec2I
---@return number
function vec2.angle(vector) end

---@param vector Vec2F|Vec2I
---@param angle number
---@return Vec2F
function vec2.rotate(vector, angle) end

---@param angle number
---@param magnitude number|nil
---@return Vec2F
function vec2.withAngle(angle, magnitude) end

---@param a0 Vec2F|Vec2I
---@param a1 Vec2F|Vec2I
---@param b0 Vec2F|Vec2I
---@param b1 Vec2F|Vec2I
---@return Vec2F?
function vec2.intersect(a0, a1, b0, b1) end

---@param vector1 Vec2F|Vec2I
---@param vector2 Vec2F|Vec2I
---@return number
function vec2.dot(vector1, vector2) end

---@param vector Vec2F|Vec2I
---@return Vec2F
function vec2.floor(vector) end

---@param vector Vec2F|Vec2I
---@param target Vec2F|Vec2I
---@param rate number
---@return Vec2F|Vec2I
function vec2.approach(vector, target, rate) end

---@param vector Vec2F|Vec2I
---@param precision number
---@return string
function vec2.print(vector, precision) end

---@param ratio number
---@param a Vec2F|Vec2I
---@param b Vec2F|Vec2I
---@return Vec2F
function vec2.lerp(ratio, a, b) end
