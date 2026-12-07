---@meta


---@class CanvasWidget
CanvasWidget = {}

--- Returns the size of the canvas.
---@return Vec2I
function CanvasWidget:size() end

--- Clears the canvas.
function CanvasWidget:clear() end

--- Returns the mouse position relative to the canvas.
---@return Vec2I
function CanvasWidget:mousePosition() end

--- Draws an image to the canvas.
---@param image string
---@param position Vec2F
---@param scale number?
---@param color Color?
---@param centered boolean?
function CanvasWidget:drawImage(image, position, scale, color, centered) end

--- Draws an image to the canvas, centered on position, with slightly different options.
---@param image string
---@param position Vec2F
---@param scale Vec2F|number
---@param color Color
---@param rotation number
function CanvasWidget:drawImageDrawable(image, position, scale, color, rotation) end

--- Draws a rect section of a texture to a rect section of the canvas.
---@param texName string
---@param texCoords RectF
---@param screenCoords RectF
---@param color Color
function CanvasWidget:drawImageRect(texName, texCoords, screenCoords, color) end

--- Draws an image tiled (and wrapping) within the specified screen area.
---@param image string
---@param offset Vec2F
---@param screenCoords RectF
---@param scale number
---@param color Color
function CanvasWidget:drawTiledImage(image, offset, screenCoords, scale, color) end

--- Draws a line on the canvas.
---@param start Vec2F
---@param endd Vec2F
---@param color Color
---@param lineWidth number
function CanvasWidget:drawLine(start, endd, color, lineWidth) end

--- Draws a filled rectangle on the canvas.
---@param rect RectF
---@param color Color
function CanvasWidget:drawRect(rect, color) end

--- Draws a polygon on the canvas.
---@param poly PolyF
---@param color Color
---@param lineWidth number
function CanvasWidget:drawPoly(poly, color, lineWidth) end

--- Draws a list of filled triangles to the canvas.
---@param triangles PolyF[]
---@param color Color
function CanvasWidget:drawTriangles(triangles, color) end

--- Draws text on the canvas. textPositioning is in the format: ```lua { position = {0, 0} horizontalAnchor = "left", -- left, mid, right verticalAnchor = "top", -- top, mid, bottom wrapWidth = nil -- wrap width in pixels or nil } ```
---@param text string
---@param textPositioning table
---@param fontSize number
---@param color Color
---@param lineSpacing number
---@param directives string
function CanvasWidget:drawText(text, textPositioning, fontSize, color, lineSpacing, directives) end