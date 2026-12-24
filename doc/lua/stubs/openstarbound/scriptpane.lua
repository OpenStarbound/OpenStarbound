---@meta

--- pane API
---@class OpenStarboundPane
pane = {}

--- Returns the root widget of the pane as a table of widget callbacks, equivalent to calling `widget` helpers on the pane itself. This is especially useful when a script pane needs to call functions such as `widget.getChildAt` on its root. ---
---@return LuaCallbacks
function pane.toWidget() end

--- Returns the pane's current on-screen position. ---
---@return Vec2I
function pane.getPosition() end

--- Moves the pane to the specified screen position. ---
---@param position Vec2I
---@return void
function pane.setPosition(position) end

--- Returns the pane's current size in pixels. ---
---@return Vec2I
function pane.getSize() end

--- Resizes the pane to the supplied dimensions. ---
---@param size Vec2I
---@return void
function pane.setSize(size) end

--- Returns the interface scale currently applied to the pane. This mirrors `interface.scale()` but is available directly on the pane object. ---
---@return number
function pane.scale() end

--- Returns `true` if the pane is currently being displayed. ---
---@return boolean
function pane.isDisplayed() end

--- Returns `true` if the pane currently has keyboard focus. ---
---@return boolean
function pane.hasFocus() end

--- Sets the pane's anchor to the specified value.
---@param anchor PaneAnchor
---@return void
function pane.setAnchor(anchor) end

--- Sets the pane's anchor offset to the specified value. ---
---@param offset Vec2I
---@return void
function pane.setAnchorOffset(offset) end

--- Shows the pane if it is hidden. ---
---@return void
function pane.show() end

--- Hides the pane if it is currently shown. ---
---@return void
function pane.hide() end

--- In vanilla Starbound this function returns nothing. OpenStarbound now returns widget callbacks for the newly created widget, allowing scripts to immediately operate on it without a separate `widget` lookup. ---
---@param config JsonValue
---@param widgetName string
---@return LuaCallbacks
function pane.addWidget(config, widgetName) end

--- `pane.removeWidget` now returns whether the named widget existed and was removed.
---@param widgetName string
---@return boolean
function pane.removeWidget(widgetName) end

---@alias PaneAnchor "none"|"bottomLeft"|"bottomRight"|"topLeft"|"topRight"|"centerBottom"|"centerTop"|"centerLeft"|"centerRight"|"center"

--- Returns the pane's current anchor as a string. ---
---@return PaneAnchor
function pane.anchor() end

--- Returns the pane's current anchor offset. ---
---@return Vec2I
function pane.anchorOffset() end

--- Returns the pane's current position on the screen, taking into account its anchor and offset. ---
---@return Vec2I
function pane.getScreenPosition() end

--- Moves the pane to the specified screen position, automatically calculating the appropriate position, anchor, and offset values.
---@param position Vec2I
function pane.setScreenPosition(position) end
