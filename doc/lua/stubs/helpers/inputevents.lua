---@meta
-- examples of input events:
-- [{"data":{"key":"P","mods":["Num"]},"type":"KeyDown","processed":false}]
-- [{"data":{"key":"P","mods":["Num"]},"type":"KeyDown","processed":false},{"data":{"mouseWheel":-1,"mousePosition":[659,417]},"type":"MouseWheel","processed":true}]
-- [{"data":{"mouseWheel":1,"mousePosition":[659,417]},"type":"MouseWheel","processed":true},{"data":{"key":"P","mods":["Num"]},"type":"KeyDown","processed":false},{"data":{"mouseWheel":1,"mousePosition":[659,417]},"type":"MouseWheel","processed":true}]
---@class OpenStarboundInputEventsBase
---@field processed boolean

---@class OpenStarboundInputEventsKey : OpenStarboundInputEventsBase
---@field type "KeyDown"|"KeyUp"
---@field data OpenStarboundInputEventsKeyData

---@class OpenStarboundInputEventsMouseWheel : OpenStarboundInputEventsBase
---@field type "MouseWheel"
---@field data OpenStarboundInputEventsMouseWheelData

---@alias OpenStarboundInputEvents OpenStarboundInputEventsKey|OpenStarboundInputEventsMouseWheel

---@class OpenStarboundInputEventsKeyData
---@field key string
---@field mods string[]

---@class OpenStarboundInputEventsMouseWheelData
---@field mouseWheel number
---@field mousePosition number[]