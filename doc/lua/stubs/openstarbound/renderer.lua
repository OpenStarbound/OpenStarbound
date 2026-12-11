---@meta

--- renderer API
---@class OpenStarboundRenderer
renderer = {}

--- Enables or disables a post process shader group. If save is true, this change is saved to configuration as well. ---
---@param group string
---@param enabled boolean
---@param save boolean
---@return void
function renderer.setPostProcessGroupEnabled(group, enabled, save) end

--- Returns true if the specified post process group is enabled. ---
---@param group string
---@return boolean
function renderer.postProcessGroupEnabled(group) end

--- Returns every post process group. Identical to grabbing them from client.config with root.assetJson. ---
---@return JsonValue
function renderer.postProcessGroups() end

--- Sets the specified scriptable parameter of the specified shader effect to the provided value. This is accessed from the shader as a uniform and must be defined in the effect's configuration. ---
---@param effectName string
---@param parameterName string
---@param value JsonValue
---@return JsonValue
function renderer.setEffectParameter(effectName, parameterName, value) end

--- Returns the specified scriptable parameter of the specified shader effect.
---@param effectName string
---@param parameterName string
---@return JsonValue
function renderer.getEffectParameter(effectName, parameterName) end

--- Returns how many game updates have run since the last frame was rendered. Values above zero mean the client is skipping frames to keep up with the update rate. ---
---@return number
function renderer.framesSkipped() end

--- Sets how many passes the specified labelled post process layer runs. ---
---@param layer string
---@param passes number
function renderer.setPostProcessLayerPasses(layer, passes) end
