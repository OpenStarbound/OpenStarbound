# Player

The `player` table now contains bindings which contains functions to save/load, access and modify the player's identity, mode, aim, emote and more.

---

#### `Json` player.save()

Serializes the player to Json the same way Starbound does for disk storage and returns it.

---

#### `void` player.load(`Json` save)

Reloads the player from a Json **save**. This will reset active ScriptPanes and scripts running on the player.

---

#### `String` player.name()

Returns the player's name.

---

#### `void` player.setName(`String` name)

Sets the player's name.

---

#### `String` player.description()

Returns the player's description.

---

#### `void` player.setDescription(`String` description)

Sets the player's description. The new description will not be networked until the player warps or respawns.

---

#### `void` player.refreshHumanoidParameters()

Refreshes the active humanoid parameters by re-building the current humanoid instance.

This must be called when certain values in the humanoid config would be changed by a parameter, such as the animationConfig and movementParameters.

This is implicitly called whenever the current humanoid identity's species or imagePath changes.

This has to network the humanoid identity and humanoid parameters as intialization arguments for the new instance, so only use it when necessary.

---

#### `void` player.setHumanoidParameter(`String` key `Json` value)

Sets a parameter that overwrites a value in the humanoid config.

---

#### `void` player.setHumanoidParameters(`JsonObject` parameters)

Replaces the current table of humanoid parameters that overwrite values in the humanoid config.

---

#### `Maybe<Json>` player.getHumanoidParameter(`String` key)

Gets a humanoid parameter.

---

#### `JsonObject` player.getHumanoidParameters()

Gets a table of all the humanoid parameters.

---

#### `JsonObject` player.humanoidConfig(`bool` withOverrides)

Gets the active humanoid config.

If withOverrides is true, returns it with the overrides applied by armor.

The humanoid config controls how the player is animated, as well as their movement properties.

---

#### `void` player.setSpecies(`String` species)

Sets the player's species. Must be a valid species.

Implicitly calls `player.refreshHumanoidParameters()` if species is changed.

---

#### `void` player.setGender(`String` gender)

Sets the player's gender.

---

#### `String` player.imagePath()

If the player has a custom humanoid image path set, returns it. otherwise, returns `nil`.

#### `void` player.setImagePath(`String` imagePath)

Sets the player's image path. Specify `nil` to remove the image path.

Implicitly calls `player.refreshHumanoidParameters()` if imagePath is changed.

---

#### `Personality` player.personality()

Returns the player's personality as a `table` containing a `String` idle, `String` armIdle, `Vec2F` headOffset and `Vec2F` armOffset.

---

#### `void` player.setPersonality(`Personality` personality)

Sets the player's personality. The **personality** must be a `table` containing at least one value as returned by `player.personality()`.

---

#### `String` player.bodyDirectives()

Returns the player's body directives.

---

#### `void` player.setBodyDirectives(`String` bodyDirectives)

Sets the player's body directives.

---

#### `String` player.emoteDirectives()

Returns the player's emote directives.

---

#### `void` player.setEmoteDirectives(`String` emoteDirectives)

Sets the player's emote directives.

---

#### `void` player.setHair(`String` hairGroup, `String` hairType, `String` hairDirectives)

Sets the player's hair group, type, and directives.

---

#### `String` player.hairGroup()

Returns the player's hair group.

---

#### `void` player.setHairGroup(`String` hairGroup)

Sets the player's hair group.

---

#### `String` player.hairType()

Returns the player's hair type.

---

#### `void` player.setHairType(`String` hairType)

Sets the player's hair type.

---

#### `String` player.hairDirectives()

Returns the player's hair directives.

---

#### `void` player.setHairDirectives(`String` hairDirectives)

Sets the player's hair directives.

---

#### `String` player.facialHair()

Returns the player's facial hair type. Same as player.facialHairType?

---

#### `void` player.setFacialHair(`String` facialHairGroup, `String` facialHairType, `String` facialHairDirectives)

Sets the player's facial hair group, type, and directives.

---

#### `String` player.facialHairType()

Returns the player's facial hair type.

---

#### `void` player.setFacialHairType(`String` facialHairType)

Sets the player's facial hair type.

---

#### `String` player.facialHairGroup()

Returns the player's facial hair group.

---

#### `void` player.setFacialHairGroup(`String` facialHairGroup)

Sets the player's facial hair group.

---

#### `String` player.facialHairDirectives()

Returns the player's facial hair directives.

---

#### `void` player.setFacialHairDirectives(`String` facialHairDirectives)

Sets the player's facial hair directives.

---

#### `String` player.facialMask()

Returns the player's facial mask group.

---

#### `void` player.setFacialMask(`String` facialMaskGroup, `String` facialMaskType, `String` facialMaskDirectives)

Sets the player's facial mask group, type, and directives.

---

#### `String` player.facialMaskDirectives()

Returns the player's facial mask directives.

---

#### `void` player.setFacialMaskDirectives(`String` facialMaskDirectives)

Sets the player's facial mask directives.

---

#### `PlayerMode` player.mode()

Returns the player's mode.

---

#### `void` player.setMode(`String` mode)

Sets the player's mode. **mode** must be either `"casual"`, `"survival"` or `"hardcore"`.

---

#### `Color` player.favoriteColor()

Returns the player's favorite color.
It is used for the beam shown when wiring, placing, and highlighting with beam-tools (Matter Manipulator).

---

#### `void` player.setFavoriteColor(`Color` color)

Sets the player's favorite color. **color** can have an optional fourth value for transparency.

---

#### `Vec2F` player.aimPosition()

Returns the player's aim position.

---

#### `void` player.emote(`String` emote, [`float` cooldown])

Makes the player do an emote with the default cooldown unless a **cooldown** is specified.

---

#### `String, float` player.currentEmote()

Returns the player's current emote and the seconds left in it.

---

#### `Maybe<bool>` player.armorVisible(`String` slotName)

Returns whether the player's armor in the specified slot is visible. Returns `nil` if the slot doesn't exist.

---

#### `void` player.setArmorVisible(`String` slotName, `bool` visible)

Sets whether the player's armor in the specified slot is visible.

---

#### `unsigned` player.actionBarGroup()

Returns the player's active action bar.

---

#### `void` player.setActionBarGroup(`unsigned` barId)

Sets the player's active action bar.

---

#### `Variant<unsigned, EssentialItem>` player.selectedActionBarSlot()

Returns the player's selected action bar slot.

---

#### `void` player.setSelectedActionBarSlot(`Variant<unsigned, EssentialItem>` slot)

Sets the player's selected action bar slot.

---

#### `void` player.setDamageTeam(`DamageTeam` team)

Sets the player's damage team. This must be called every frame to override the current damage team that the server has given the player (normally controlled by /pvp)

---

#### `void` player.say(`String` line)

Makes the player say a string.

---

#### `Json` player.humanoidIdentity()

Returns the specific humanoid identity of the player, containing information such as hair style and idle pose.

---

#### `void` player.setHumanoidIdentity(`Json` humanoidIdentity)

Sets the specific humanoid identity of the player.

Implicitly calls `player.refreshHumanoidParameters()` if species or imagePath is changed.

---

#### `ItemDescriptor` player.item(`ItemSlot` itemSlot)

Returns the contents of the specified itemSlot.

---

#### `void` player.setItem(`ItemSlot` itemSlot, `ItemDescriptor` item)

Puts the specified item into the specified itemSlot.
Item slots in item bags are structured like so: `{String bagName, int slot}`

---

#### `int` player.itemBagSize(`String` itemBagName)

Returns the size of an item bag.

---

#### `bool` player.itemAllowedInBag(`String` itemBagName, `ItemDescriptor` item)

Returns whether the specified item can enter the specified item bag.

---

#### `ActionBarLink` player.actionBarSlotLink(`int` slot, `String` hand)

Returns the contents of the specified action bar link slot's specified hand.

---

#### `bool` player.setActionBarSlotLink(`int` slot, `String` hand, `ItemSlot` itemSlot)

Links the specified slot's hand to the specified itemSlot.

---

#### `Float` player.interactRadius()

Returns the player's interact radius.

---

#### `void` player.setInteractRadius(`Float` interactRadius)

Sets the player's interact radius. This does not persist upon returning to the main menu.

---

#### `JsonArray` player.availableRecipes()

Returns all the recipes the player can craft with their currently held items and currencies.

---

#### `String` player.currentState()

Returns the player's current movement state.

<details><summary><b>Player States</b></summary>
idle<br>
walk<br>
run<br>
jump<br>
fall<br>
swim<br>
swimIdle<br>
lounge<br>
crouch<br>
teleportIn<br>
teleportOut<br>
</details>

---

#### `List<Json>` player.teamMembers()

Returns an array, each entry being a table with `name`, `uuid`, `entity`, `healthPercentage` and `energyPercentage`

---

#### `bool` player.isCodexKnown(`String` codexId)

Returns `true` if the player knows the specified codexId, and `false` otherwise.

---

#### `bool` player.isCodexRead(`String` codexId)

Returns `true` if the player has read the specified codexId, and `false` otherwise.

---

#### `bool` player.markCodexRead(`String` codexId)

Marks the specified codexId as read by the player. Returns `true` if the codex is known by the player and was marked as unread and `false` otherwise.

---

#### `bool` player.markCodexUnread(`String` codexId)

Marks the specified codexId as not read by the player. Returns `true` if the codex is known by the player and was marked as read and `false` otherwise.

---

#### `void` player.learnCodex(`String` codexId, [`bool` markRead])

Make the player learn the specified codexId. If markRead is `true`, then the codex will be marked as read by default.

---

#### `Json` player.getCodexes()

Returns a JSON object of key-value pairs, which are the codex ID and read status respectively.

---

#### `String` player.getNewCodex()

Returns the codex ID of the newest codex not read and `nil` otherwise.

---

#### `Maybe<LuaValue>` player.callQuest(`String` questId, `String` functionName, `LuaVariadic` args)

Calls a function in the specified quest script.

---

#### `Bool` player.canTurnInQuest(`String` questId)

Returns `true` if the player can turn in the specified quest.

---

#### `Maybe<Json>` player.currentQuest()

Returns the current quest as JSON, or `nil` if no quest is active.

---

#### `Maybe<String>` player.currentQuestId()

Returns the current quest ID, or `nil` if no quest is active.

---

#### `void` player.dance(`String` dance)

Makes the player perform a dance. Pass `nil` to stop dancing.

---

#### `LuaTable` player.effectsAnimator()

Returns the effects animator callbacks table for the player.

---

#### `String` player.nametag()

Returns the player's nametag.

---

#### `Json` player.quest(`String` questId)

Returns quest information as JSON.

---

#### `StringList` player.questIds()

Returns a list of all quest IDs the player has.

---

#### `Json` player.questObjectives(`String` questId)

Returns the objectives for the specified quest.

---

#### `String` player.questPortrait(`String` questId)

Returns the portrait for the specified quest.

---

#### `String` player.questState(`String` questId)

Returns the state of the specified quest.

---

#### `Bool` player.removeTeleportBookmark(`Json` bookmarkConfig)

Removes a teleport bookmark. Returns `true` if successful.

---

#### `StringList` player.serverQuestIds()

Returns a list of server quest IDs.

---

#### `void` player.setAnimationParameter(`String` parameterName, `Json` value)

Sets an animation parameter for the player's humanoid animator.

---

#### `void` player.setNametag(`String` nametag)

Sets the player's nametag.

---

#### `void` player.setTrackedQuest(`String` questId)

Sets the currently tracked quest.

---

#### `void` player.stopLounging()

Makes the player stop lounging.

---

#### `String` player.trackedQuestId()

Returns the ID of the currently tracked quest.

---

#### `void` player.setCameraFocusEntity([`EntityId` entity])

Sets that player's camera to be centered on the position of the specified entity, or recenters the camera on the player's position if no entity id is specified.

---

#### `void` player.interactWithEntity([`EntityId` entity])

Attempts to interact with the specified entity in the same way the player would from hovering over it and pressing the interact keybind.
