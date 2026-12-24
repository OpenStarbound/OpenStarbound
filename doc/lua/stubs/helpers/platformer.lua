---@meta

---@class PlatformerAStar
platformer = {}

--- Explores the path up to the specified node count limit. Returns `true` if the pathfinding is complete and `false` if it is still incomplete. If nodeLimit is unspecified, this will search up to the configured maximum number of nodes, making it equivalent to world.platformerPathStart.
---@param nodeLimit number
---@return boolean
function platformer:explore(nodeLimit) end

--- Returns the completed path. ---
---@return PlatformerAStar::Path
function platformer:result() end
