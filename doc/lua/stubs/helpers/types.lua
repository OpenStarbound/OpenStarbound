---@meta
---@diagnostic disable: unused-local

--- Basic vector and geometric types

---@class Vec2F
---@field [1] number X coordinate
---@field [2] number Y coordinate

---@class Vec2I
---@field [1] number X coordinate
---@field [2] number Y coordinate

---@class Vec2U
---@field [1] number X coordinate (number)
---@field [2] number Y coordinate (number)

---@class Vec3I
---@field [1] number X coordinate
---@field [2] number Y coordinate
---@field [3] number Z coordinate

---@class RectF
---@field [1] number X min
---@field [2] number Y min
---@field [3] number X max
---@field [4] number Y max

---@class RectI
---@field [1] number X min
---@field [2] number Y min
---@field [3] number X max
---@field [4] number Y max

---@class RectU
---@field [1] number X min (number)
---@field [2] number Y min (number)
---@field [3] number X max (number)
---@field [4] number Y max (number)


---@class PolyF
---@field [number] Vec2F Array of polygon vertices

---@class Line2F
---@field [1] Vec2F Start point
---@field [2] Vec2F End point

---@class Color
---@field [1] number Red (0-255)
---@field [2] number Green (0-255)
---@field [3] number Blue (0-255)
---@field [4] number? Alpha (0-255)

---@class Mat3F
---@field [number] number 3x3 matrix values

--- Entity and world types

---@alias EntityId number

---@alias ConnectionId number

---@alias DungeonId number

---@alias WorldId number

---@class CelestialCoordinate
---@field x number
---@field y number
---@field z number
---@field planet number
---@field satellite number

---@class SystemLocation
---@field location Vec2F
---@field systemIndex number

---@class Orbit
---@field target Vec3I
---@field direction number
---@field enterTime number
---@field enterAngle number

--- Item and inventory types

---@class ItemDescriptor
---@field name string Item name
---@field count number Item count
---@field parameters JsonValue Item parameters

---@class BagSlot
---@field bagName string
---@field bagSlotIndex number

---@class ItemSlot
---@field item ItemDescriptor
---@field slotIndex number

--- Damage and combat types

---@class DamageRequest
---@field damageType string
---@field damage number
---@field damageSourceKind string
---@field sourceEntityId EntityId
---@field teamType string
---@field teamNumber number
---@field hitType string
---@field knockbackMomentum Vec2F

---@class DamageSource
---@field sourceEntityId EntityId
---@field line Line2F
---@field poly PolyF
---@field damage number
---@field damageType string
---@field damageArea PolyF
---@field team DamageTeam
---@field trackSourceEntity boolean
---@field rayCheck boolean

---@class DamageTeam
---@field type string
---@field team number

---@class Drawable
---@field image? string
---@field line? Line2F
---@field width? number
---@field poly? PolyF
---@field transformation? Mat3F
---@field position? Vec2F
---@field color? Color | string
---@field fullbright? boolean
---@field centered? boolean
---@field rotation? number
---@field mirrored? boolean
---@field scale? number



--- Status and stat types

---@class StatModifier
---@field stat string
---@field amount? number
---@field baseMultiplier? number
---@field effectiveMultiplier? number

---@alias StatModifierGroupId string

--- NPC and personality types

---@class Personality
---@field idle string
---@field armIdle string
---@field headOffset Vec2F
---@field armOffset Vec2F

--- Collection types

--- A Lua value that can be serialized as JSON.
---@alias JsonValue nil | boolean | number | string | JsonValue[] | table<string | number, JsonValue>

---@alias CollisionSet string[]

---@class LiquidLevel
---@field [1] number
---@field [2] number

--- Miscellaneous types

---@alias Uuid string

