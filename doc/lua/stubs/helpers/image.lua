---@meta

--- image API
---@class Image
image = {}

--- Returns the size of the image
---@return Vec2U image size
function image:size() end

--- Draws an image on top of the current one
---@param position Vec2U position to draw at
---@param source Image source image
function image:drawInto(position, source) end

--- Copies an image into the current one
---@param position Vec2U position to copy to
---@param source Image source image
function image:copyInto(position, source) end

--- Sets the color of a pixel
---@param x number X coordinate
---@param y number Y coordinate
---@param color Color pixel color
function image:set(x, y, color) end

--- Gets the color of a pixel
---@param x number X coordinate
---@param y number Y coordinate
---@return Color pixel color
function image:get(x, y) end

--- Returns a sub-image
---@param min Vec2U minimum position
---@param size Vec2U sub-image size
---@return Image sub-image
function image:subImage(min, size) end

--- Processes the image using directives
---@param directives string processing directives string
---@return Image processed image
function image:process(directives) end
