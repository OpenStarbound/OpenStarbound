---@meta

---@class PerlinConfig
---@field seed number Seed value used to initialize the source.
---@field type string Type of noise to use. Valid types are "perlin", "billow" or "ridgedMulti".
---@field octaves int Number of octaves of noise to use. Defaults to 1.
---@field frequency double Defaults to 1.0.
---@field amplitude double Defaults to 1.0.
---@field bias double Defaults to 0.0.
---@field alpha double Defaults to 2.0.
---@field beta double Defaults to 2.0.
---@field offset double Defaults to 1.0.
---@field gain double Defaults to 2.0.

---@class PerlinSource
perlinsource = {}

function perlinsource:get() end