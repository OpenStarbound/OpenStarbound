-- Revert cursor frames if a mod replaced cursors.png with a SD version again
-- Otherwise, scale down our HD cursors
if assets.image("/cursors/cursors.png"):size()[1] == 64 then
  local path = "/cursors/opensb/revert.cursor.patch"
  assets.add(path, '{"scale":null}')
  assets.patch("/cursors/inspect.cursor", path)
  assets.patch("/cursors/link.cursor", path)
  assets.patch("/cursors/pointer.cursor", path)
  path = "/cursors/opensb/revert.frames.patch"
  assets.add(path, '{"frameGrid":{"size":[16,16]}}')
  assets.patch("/cursors/cursors.frames", path)
else
  local cursors = assets.json("/cursors/cursors.frames:frameGrid.names")
  local path = "/cursors/%s.cursor.patch"
  for i = 1, #cursors do
    for j = 1, #cursors[i] do
      assets.add(string.format(path, cursors[i][j]), '{"scale":1}')
    end
  end
end

-- Add object patches
local objects = assets.byExtension("object")
local path = "/objects/opensb/object.patch.lua"
for i = 1, #objects do
  assets.patch(objects[i], path)
end

assets.patch(
  "/interface/windowconfig/songbook.config",
  "/interface/windowconfig/songbook_search_patch.lua"
)

assets.patch(
  "/interface/windowconfig/playerinventory.config",
  "/interface/windowconfig/inventory_cosmetics_patch.lua"
)

-- Relocate songs to the /songs/ folder

local songs = assets.byExtension("abc")
local count = 0

for i = 1, #songs do
  local song = songs[i]
  if song:sub(1, 7) ~= "/songs/" then
    local data = assets.bytes(song)
    assets.erase(song)
    assets.add("/songs" .. song, data)
    count = count + 1
  end
end

if count > 0 then
  sb.logInfo("Moved %s misplaced songs to /songs/", count)
end

-- pre generating the 20 occupant slot animations so we're not wasting time generating the same thing multiple times later
local chestLegsSortOrder = { 14, 8, 2, 0, 15, 9, 3, 1, 4, 5, 6, 7, 10, 11, 12, 13, 16, 17, 18, 19 }
for _, path in ipairs(assets.scan("/humanoid/", "cosmetic.animation")) do
    local merged = {}
    for i = 1, 20 do
        merged = sb.jsonMerge(merged, sb.parseJson(assets.bytes(path):gsub(
            '<slot>', tostring(i)
        ):gsub(
            '"zLevelSlot"%s*:%s*(%d+%.%d+)', '"zLevel":%1' .. string.format('%04i', i)
        ):gsub(
            '"flippedZLevelSlot"%s*:%s*(%d+%.%d+)', '"flippedZLevel":%1' .. string.format('%04i', i)
        ):gsub(
            '"zLevelChestLegsSlot"%s*:%s*(%d+%.%d+)', '"zLevel":%1' .. string.format('%04i', chestLegsSortOrder[i])
        ):gsub(
            '"flippedZLevelChestLegsSlot"%s*:%s*(%d+%.%d+)', '"flippedZLevel":%1' .. string.format('%04i', chestLegsSortOrder[i])
        ):gsub(
            '"zLevelSlot"%s*:%s*(%-%d+%.%d+)', '"zLevel":%1' .. string.format('%04i', 20 - i)
        ):gsub(
            '"flippedZLevelSlot"%s*:%s*(%-%d+%.%d+)', '"flippedZLevel":%1' .. string.format('%04i', 20 - i)
        ):gsub(
            '"zLevelChestLegsSlot"%s*:%s*(%-%d+%.%d+)', '"zLevel":%1' .. string.format('%04i', 20 - chestLegsSortOrder[i])
        ):gsub(
            '"flippedZLevelChestLegsSlot"%s*:%s*(%-%d+%.%d+)', '"flippedZLevel":%1' .. string.format('%04i', 20 - chestLegsSortOrder[i])
        )))
    end
    assets.add(path, sb.printJson(merged))
end

-- defining cinematic paths for installed species in new tables for cinematics
local clientConfig = assets.json("/client.config")
local clientConfigPatch = {
  speciesIntroCinematic = {},
  speciesWarpCinematic = {},
  speciesDeployCinematic = {},
  speciesRespawnCinematic = {},
}
local function validateSpeciesCinematicPath(species, basePath)
  local path = basePath:gsub("<species>", species)
  if path == "" then 
    return ""
  elseif not assets.exists(path) then
    sb.logWarn("Species '%s' cinematic '%s' does not exist.", species, path)
    return ""
  end
  return path
end
for _, path in ipairs(assets.byExtension("species")) do
  local speciesConfig = assets.json(path)
  if not clientConfig.speciesIntroCinematic[speciesConfig.kind] then
    clientConfigPatch.speciesIntroCinematic[speciesConfig.kind] = validateSpeciesCinematicPath(speciesConfig.kind, clientConfig.introCinematic)
  end
  if not clientConfig.speciesWarpCinematic[speciesConfig.kind] then
    clientConfigPatch.speciesWarpCinematic[speciesConfig.kind] = validateSpeciesCinematicPath(speciesConfig.kind, clientConfig.warpCinematic)
  end
  if not clientConfig.speciesDeployCinematic[speciesConfig.kind] then
    clientConfigPatch.speciesDeployCinematic[speciesConfig.kind] = validateSpeciesCinematicPath(speciesConfig.kind, clientConfig.deployCinematic)
  end
  if not clientConfig.speciesRespawnCinematic[speciesConfig.kind] then
    clientConfigPatch.speciesRespawnCinematic[speciesConfig.kind] = {
      casual = validateSpeciesCinematicPath(speciesConfig.kind, clientConfig.respawnCinematic:gsub("<mode>", "casual")),
      survival = validateSpeciesCinematicPath(speciesConfig.kind, clientConfig.respawnCinematic:gsub("<mode>", "survival")),
      hardcore = ""
    }
  end
end
assets.add("/client.config.patch", sb.printJson(clientConfigPatch))
