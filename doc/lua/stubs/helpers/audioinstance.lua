---@meta

--- AudioInstance userdata (OpenStarbound). Returned by `localAnimator.playAudio` and `widget.playSound`, allows to control a sound that is already playing.

---@alias MixerGroup "Effects"|"Music"|"Cinematic"|"Instruments"

---@class AudioInstance
AudioInstance = {}

--- Returns the world position of the sound, or `nil` if the sound is not positional. ---
---@return Vec2F?
function AudioInstance:position() end

--- Sets the world position of the sound. Pass `nil` to make the sound non-positional. ---
---@param position? Vec2F
function AudioInstance:setPosition(position) end

--- Moves the sound by the specified distance. If the sound has no position, sets the position to zero before translating. ---
---@param distance Vec2F
function AudioInstance:translate(distance) end

--- Returns the range multiplier of the sound. ---
---@return number
function AudioInstance:rangeMultiplier() end

--- Sets the range multiplier of the sound. ---
---@param rangeMultiplier number
function AudioInstance:setRangeMultiplier(rangeMultiplier) end

--- Sets the volume of the sound, optionally ramping to it over `rampTime` seconds. ---
---@param volume number
---@param rampTime? number
function AudioInstance:setVolume(volume, rampTime) end

--- Sets the pitch multiplier of the sound, optionally ramping to it over `rampTime` seconds. ---
---@param pitchMultiplier number
---@param rampTime? number
function AudioInstance:setPitchMultiplier(pitchMultiplier, rampTime) end

--- Returns the remaining loops of the sound. ---
---@return number
function AudioInstance:loops() end

--- Sets the remaining loops of the sound, set to 0 to stop looping. ---
---@param loops number
function AudioInstance:setLoops(loops) end

--- Returns the current playing time position of the sound, in seconds. ---
---@return number
function AudioInstance:currentTime() end

--- Returns the total length of the sound, in seconds. ---
---@return number
function AudioInstance:totalTime() end

--- Seeks the sound to the specified time, in seconds. ---
---@param time number
function AudioInstance:seekTime(time) end

--- Returns the mixer group of the sound. ---
---@return MixerGroup
function AudioInstance:mixerGroup() end

--- Sets the mixer group of the sound. ---
---@param mixerGroup MixerGroup
function AudioInstance:setMixerGroup(mixerGroup) end

--- If set, uses wall clock time in milliseconds to set a precise start time for the sound. Pass `nil` to clear it. ---
---@param clockStartTime? number
function AudioInstance:setClockStart(clockStartTime) end

--- If set, uses wall clock time in milliseconds to set a precise stop time for the sound, fading out over `fadeOutTime` milliseconds. Pass `nil` to clear it. ---
---@param clockStopTime? number
---@param fadeOutTime? number
function AudioInstance:setClockStop(clockStopTime, fadeOutTime) end

--- Stops the sound, optionally ramping the volume down over `rampTime` seconds. ---
---@param rampTime? number
function AudioInstance:stop(rampTime) end

--- Returns `true` if the sound has finished playing. ---
---@return boolean
function AudioInstance:finished() end
