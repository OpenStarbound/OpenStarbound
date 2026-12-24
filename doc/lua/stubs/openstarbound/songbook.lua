---@meta

--- songbook API
---@class OpenStarboundSongbook
songbook = {}

--- Returns a string containing the instrumentalist's current band. Defaults to `""`. ---
---@return string
function songbook.band() end

--- Returns the notes of the song currently being played. ---
---@return song
function songbook.song() end
--- Updates the instrument and the position of the instrumentalist and keeps the playback alive. Has to be called regularly while the song is playing, otherwise the playback stops after a few updates. ---
---@param instrument string
---@param position Vec2F
function songbook.keepAlive(instrument, position) end

--- Causes the instrumentalist to stop playing. ---
---@return void
function songbook.stop() end

--- Returns whether the instrumentalist is playing a song. ---
---@return boolean
function songbook.active() end

--- Returns whether the instrumentalist is currently performing part of a song. ---
---@return boolean
function songbook.instrumentPlaying() end
--- Starts playing the specified song. `timeSource` is the name of the band to synchronize playback with. ---
---@param song Song
---@param timeSource string
function songbook.play(song, timeSource) end

--- Returns the type of instrument last played, as determined by the instrument's `kind` value. Defaults to `""`.
---@return string
function songbook.instrument() end
