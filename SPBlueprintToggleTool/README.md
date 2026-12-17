# SP Blueprint Toggle Tool

Version 1.1.9 is a SilverPalace Unreal Engine 5.4 editor plugin that generates character material toggle Blueprints, assigns skeletal mesh material slots in bulk, creates four-texture material instances, and exports selected cooked assets.

## Features

- Generate show/hide Blueprints for one or several material sections.
- Keep outfits in sync on [scene NPCs](#scene-npcs), [following companions](#following-companions) and during [supported real-time dialogue](#real-time-dialogue).
- Keep individual custom slots visible, hidden or synchronized with an existing visibility toggle.
- Cycle between material groups of different sizes with `5+6;8+10+12`; a semicolon cycle does not add a hide-all state.
- Generate multi-texture cycle Blueprints for one or several material slots.
- Generate runtime RGB channel gain tuners for the `LightMap` and `ID_Tex` of existing materials, without packaging new materials.
- Plain keys, symbol keys, and `ctrl`, `shift`, `alt` combinations.
- Create the character's AnimBP and SaveGame Blueprint in the character folder and bind the AnimBP as the skeletal mesh's post-process Anim Blueprint.
- Create the Anim Blueprint variable, the SaveGame variable, and the load/save logic from the Anim Variable name.
- In Texture switch mode, analyze the material slots of the AnimBP's preview skeletal mesh and fill Material Slot(s) grouped by material.
- Scan the materials in the character folder and assign them to skeletal mesh slots by slot name or in bulk.
- Create a four-texture material instance from a selected material.
- Pick cooked files to export from the project asset list, keeping the original folder structure.
- Optionally start an external packager after exporting.
- Optionally open the exported character folder after exporting.
- Toggle Tree: a node graph for nested toggles, with Texture Switch and Material Switch nodes (see below).

## Installation

Place the plugin in `SilverPalace/Plugins/SP mod tools/SPBlueprintToggleTool`. Enable **SP Blueprint Toggle Tool** in the Plugins window, restart the UE 5.4 editor, and open **Tools > SP Blueprint Toggle Tool**. Building this editor module from source requires the Win64 C++ toolchain.

### Script library

`unreal.SPModScriptLibrary` exposes the tool to editor Python and automation (for example an MCP server driving the running editor). Functions that take or return JSON use compact JSON strings with `success` and `errors`; nothing is saved unless the call asks for it.

- Materials: `get_visible_material_parameters` (what the material instance editor lists, from `FMaterialEditorUtilities::GetVisibleMaterialParameters`), `get_material_expressions`, `is_static_switch_overridden`, `clear_material_instance_parameter` (static switch and component mask overrides).
- Editors: `get_open_asset_editors`, `is_asset_open_in_editor`.
- Toggle Tree: `describe_toggle_graph`, `check_toggle_graph` (what Compile checks, nothing changed), `refresh_toggle_graph_slots` (the Refresh button), `generate_toggle_graph` (the Compile button), `edit_toggle_graph` (a JSON list of add / set / connect / disconnect / remove / set_target operations applied as one undo step; a failing batch is undone).
- Generators: `generate_toggle` (the four classic modes from JSON) and `build_material_instance` (the Material Instance tool).

## Blueprint toggles

In `Settings`, choose the Animation Blueprint, the SaveGame Blueprint and the character folder. The choices are saved in the project configuration and are still there after closing and reopening the tool. When the character folder changes, the tool looks for the AnimBP and SaveGame Blueprint in that folder and fills in the paths above. The character folder is also where the tool looks for the character's materials.
`Create AnimBP + SaveGame and bind Skeletal Mesh` creates an Animation Blueprint and a SaveGame Blueprint named after the character, connects `Input Pose` to `Output Pose` in the AnimGraph, and sets the Animation Blueprint as the character skeletal mesh's post-process Anim Blueprint.

The character picker starts at `/Game/ArtRes/CharRes/Hero`. Selecting `Rosy/Default/Role`, `Rosy/Default/Role/Meshes/Combat`, or its `Show` counterpart yields `Rosy_animbp` and `Rosy_save` in the selected folder. The tool searches subfolders for a skeletal mesh with `_Body` in its name, then `_skin`, ignoring case. If both searches are empty it uses the first skeletal mesh. The editor and Python tools use the same character name for save slots.

`Function Switch` selects the function:

- `Material visibility`: show/hide material sections and cycle material groups. `+` joins Material IDs that show together in one state; a semicolon cycles only the listed groups, a comma adds a final "hide all" state. `Initial State` sets the state used before any save exists; it does not change the state order.
- `Texture switch`: cycle the textures of a material.
- `Material switch`: cycle one or several material slots through chosen materials; the material list is limited to the current Character Folder.
- `RGB tuner`: generate runtime RGB gain nodes for the `LightMap`, the `ID_Tex`, or both, of an existing material.
- `Material Instance`: rebuild the material nodes and create a material instance.
- `Slot Materials`: assign materials to the skeletal mesh's material slots.

In `Texture switch` mode, `Analyze` next to `Material Slot(s)` analyzes the current AnimBP's preview skeletal mesh and groups the slots that use the same material. Picking a group fills in all of its slot IDs and the `Source Material`. The group list shows each material's thumbnail.
When picking `Texture 1/2/...`, the texture list is limited to the character folder chosen in `Settings` and its subfolders, so textures of other characters are not picked by mistake.

### Texture parameter presets

Use the arrow next to **Parameter** on a **Texture Switch** node or **Texture Parameter** in the main panel. The five presets are available before you connect a target. Choose `BaseMap`, `Lighting Blend Mask`, `MRA Map`, `NormalMap`, or `Wet Mask`. The spelling and spaces match the material instance editor.

After you connect parts to the node, **Other shared parameters** lists additional texture parameters that their materials share. You can also type a custom name. The preset list does not add parameters to materials. Each target material must expose the selected parameter. Existing nodes keep their saved names.

### Slot Visibility

1. Select the Animation Blueprint in **Settings**. Set its preview mesh to the character mesh and bind it as the mesh's Post Process Anim Blueprint.
2. Open **Slot Visibility**. Give each slot a unique name. Custom names work without a character database.
3. Click **Show all** to replace every selection, including **Always hide**. Slots controlled by a generated **Material visibility** switch or a conditional **Toggle Tree** part use **Follow toggle**. Other slots use **Always show**, including parts connected directly to **Generate** and slots with only texture or material swaps. Slots that share a material are evaluated separately.
4. Adjust individual rows as needed. **Apply** writes the rules and compiles the Animation Blueprint. **Cancel** discards the selections.

| Mode | Effect |
| --- | --- |
| Game | Removes the correction for this slot. Existing toggle nodes remain active. |
| Always show | Restores a hidden slot, including after a toggle hides it. |
| Always hide | Hides a slot when it becomes visible. |
| Follow toggle | Uses the existing switch state or the full path of parent and child states in the tree. Conflicting switches are rejected. |

Slots set by **Show all** update automatically when you generate a visibility switch or compile a tree. Adding a visibility condition changes the slot to **Follow toggle**. Removing its last condition returns it to **Always show**. If two switches give the same slot conflicting conditions, resolve the conflict before using **Show all**.

Changing one row manually takes that slot out of **Show all**. For manual rules, compiling a **Toggle Tree** still changes **Always show** to **Follow toggle** for slots connected to a switch option. For a standalone visibility switch, choose **Follow toggle** manually.

To start with a hidden part, leave Option 1 empty, connect the part to Option 2 and select Option 1 as the initial state. An existing save for that switch takes precedence. To upgrade an existing tree, compile it once in the new editor plugin.

If you use SP Panel System, compiling the tree reconnects matching panel rows to the same handlers as their hotkeys. The generator uses the panel's live sync variables to recover missing links and leaves connected rows alone. Rescan and regenerate the panel if the row mapping is ambiguous or if you change the variables, option order, labels or parent conditions. The widget stores its own ON/OFF direction.

Save the changed assets manually and cook the mesh and Animation Blueprint together. Include the SaveGame Blueprint when using toggles. To clear all corrections, choose **Reset all** and apply. You can undo changes in the editor.

The generated nodes look up each slot by name on the owning mesh during animation initialization and updates. They check each preview LOD that exists at runtime and call `ShowMaterialSection` only when the section differs from the requested state. The pass does not trigger key handlers, save operations or panel effects. Regenerating a visibility switch or tree refreshes the conditions. After reordering material slots, refresh the toggle IDs and regenerate the relevant switches before applying the rules again.

#### Character body visibility

If the head appears without the body, open **Slot Visibility** and click **Apply** with your existing rules. Save and recook the Animation Blueprint. You can keep your custom slot names.

The generated graph can restore the character's main mesh when the game hides the entire component. It requires an active post-process instance, a valid slot that should be shown, and a visible skeletal mesh attached to the body on the same character. The attached mesh asset name must contain `_Face` or `_Hair`. This check includes nested attachments. The graph changes only the main mesh's visibility flag and leaves each slot under its existing rule.

The check skips actors and components marked **Hidden in Game**, disabled post-processing and selections where all managed slots should be hidden. It needs the Animation Blueprint to run. A scene that deliberately hides only the body while keeping the head visible can also meet these conditions. Check character swaps and cutscenes after upgrading.

#### Following companions

The game can replace a scene NPC with a companion and remove the original playable character. The companion restores its own saved outfit choices even when the game suspends post-processing. Every 0.1 seconds of game time, the companion checks its visible body sections. It applies materials and texture overrides on first display, after a selection change and when it returns to view.

The companion needs an initialized post-process instance and an `SPFollowAnimationComponent`. It keeps the game's animation settings and leaves input, the panel and saving to the player. Follow modes that use the same component share this logic. Hand-holding still needs in-game confirmation.

Compile the **Toggle Tree** again or regenerate your standalone switches, save the updated Animation Blueprint, then cook and package it. Keep the existing clock, SaveGame and panel assets if your switch layout has not changed. To test, change the outfit, invite the character to follow you, then dismiss and reinvite them.

#### Scene NPCs

Visible scene NPCs (`SceneNPCActor`) that use the player's exact body mesh follow the player's outfit. They receive slot visibility, material choices and texture overrides. The player keeps control of hotkeys, the panel and saved options. NPCs keep their own animation and post-processing settings.

To upgrade a 1.1.7 graph, compile its **Toggle Tree** or regenerate its standalone switches once. Save and recook the updated Animation Blueprint. Keep the existing clock and SaveGame assets in the mod. Existing panel bindings stay connected if the switches and their options are unchanged.

To test, bring the player and a matching NPC into view. Change a part and a material, turn away, then face the NPC again. The clock refreshes visibility about every 80 ms of game time. It applies materials when the NPC first appears, returns to view or the selection changes. The source character must have registered its clock in the current world.

#### Real-time dialogue

Compile a Toggle Tree with the character's preview mesh assigned. For standalone switches, regenerate their graphs. The tool creates one `BP_SPClock_<AnimBP>` component Blueprint next to the Animation Blueprint. Use **Save All**, then cook and package the clock, updated Animation Blueprint and SaveGame Blueprint.

Keyboard controls work without a panel. If you use the separate SP Panel System plugin, rescan and regenerate the panel with version 1.0.1 or later **after** compiling the switches and before saving. Include the panel widget and interface in the cook and mod.

When the player controls this character, its Animation Blueprint registers for updates from a component on the local player controller. This lets the same instance process the player's choices while its body stops animating. The clock checks `PlotActor` components for the same skeletal mesh about every 80 ms of game time and after selection changes. It applies visibility rules to matching copies, including hidden preloads. Material and texture switches use independent dynamic instances on the dialogue mesh. The original scene animation, physics and actor visibility stay under game control.

Test by changing outfits just before dialogue, checking both near and distant shots, then changing the selection during the scene and returning to the world. A newly spawned actor can appear before the first scan. The source Animation Blueprint must have registered and still exist in the same world. Direct entry into a scene, a different body asset, a paused world or a scene that consumes keyboard input can limit synchronization or panel access. Prerecorded video is outside this feature.

#### Formation preview

Applying any **Always show**, **Always hide** or **Follow toggle** rule automatically includes the formation preview fix. All slots share one branch. Choosing **Reset all** and applying removes the branch along with the rules. For older Animation Blueprints that lack the fix, reapply the existing rules, save and recook the Animation Blueprint.

The branch runs at animation initialization only for an actor whose class name is exactly `SPPresentalRole`. It waits 0.1 seconds of world time and checks that the original post-process instance is still attached and disabled. It then attempts to enable post-processing once per instance. The branch cannot run if the game never creates the animation instance or if world time stays paused. It does not continually override a later decision to disable post-processing.

### Material group cycles

Type them into the existing `Material ID(s)` box of `Material visibility`; no extra group panel is needed.

| Input | Cycle |
| --- | --- |
| `5+6;8+10` | show 5/6 -> show 8/10 -> back to 5/6 |
| `5+6;8+10+12` | show 5/6 -> show 8/10/12 -> back to 5/6 |
| `5+6,8+10+12` | show 5/6 -> show 8/10/12 -> hide all -> back to 5/6 |
| `16` or `13+20` | the original show/hide toggle |

Full-width semicolons, commas and plus signs typed with a Chinese input method work too, and spaces around separators are allowed; groups may have different sizes. Entering a group shows all of its IDs and hides the other groups of the input; IDs that are not listed are not touched. Semicolons and commas cannot be mixed, IDs cannot repeat, and groups cannot be empty.

`Initial State` starts at 0: a two-group semicolon cycle allows 0/1, a two-group comma cycle allows 0/1/2 (2 = hide all). The key and the SaveGame still share one state variable; an existing save wins over the default. After changing an old comma cycle to a semicolon cycle, regenerate and cook the AnimBP; with SP Panel System, also rescan and regenerate the panel so it knows the new state count.

### RGB channel tuner

`RGB tuner` is for temporarily previewing how the three channels of `LightMap` and `ID_Tex` affect the character's look; once the values are settled, edit the source textures in an external image tool. It writes no SaveGame and does not change the state order of material or texture switches.

1. Choose the AnimBP and click `Analyze` next to `Material Slot(s)`.
2. Pick the target material group; the tool fills in every slot that uses the material and reads its `LightMap` and `ID_Tex` parameter textures.
3. Tick the textures to tune and click generate.
4. Scan and generate the in-game slider panel with SP Panel System.

Each channel uses a gain of `0` to `2`; the default and Reset value is `1`. The result is `clamp(source pixel x gain, 0, 255)`: 160 x 2 clamps to 255, 60 x 2 gives 120, and pixels that were 0 stay 0. A gain does not guarantee that every source value can reach the full 0 to 255 range.

Initialization creates the slot MIDs, reads the source textures and allocates the preview render targets. Each Apply redraws from the cached source. Reset restores the source textures and sets the gain to (1,1,1,1).

`Export PNG` on the panel refreshes the render target with the current gains, then exports `<source texture name>_RGB.png` to the runtime `Saved` folder. An export with the same name overwrites the old file; the uncompressed source PNG is never modified. In-game texture compression affects the exported pixels.

The preview LightMap and ID render targets have automatic mips turned off and only use the full-size level that was drawn, so turning the camera or zooming out never samples a stale smaller level. Distant previews may alias more; after Reset the source texture and its own mips are used again. Values near an ID boundary may still change the material type.

After regenerating a tuner, rescan and regenerate its panel. Cook the AnimBP, interface and widget together.

### Toggle Tree

LoyalTools-style nested toggles: any option of an outer switch can hold further switches, and a part is visible when every "variable == option" condition on its path holds (AND). The feature is independent of `Material visibility` and the other modes and does not change their generation, their `5+6;8+10` syntax, or their panel scan. All nodes and UI of this feature are in English.

Usage:

1. In `Settings`, choose the Animation Blueprint, the SaveGame Blueprint and the character folder, then click `Open Blueprint` next to `Slot Materials`. The plugin creates (or opens) a `TG_<Anim Blueprint name>` asset next to the Animation Blueprint and opens the graph editor. Clicking empty graph space shows the asset properties in `Details`: `Anim Blueprint`, `SaveGame Blueprint`, `Character Name` (save slot suffix), `Tree Name` (managed region name) and `Save Blueprints After Compile`.
2. Right-click the graph to add nodes: `Part`, `Switch`, `Texture Switch`, `Material Switch`, `Group`, `Generate`. Their settings are edited on the nodes:
   - `Switch`: `Comment`, `Variable` and `Key` text boxes (`Comment` is a note for the graph only and is not shown in game; the panel row is named after the state variable). `Option count` and `Initial option` change with `+` / `-`; changing the option count adds or removes `Option N` input pins at the bottom and keeps the links on the remaining ones. The small text box next to each `Option N` pin (also on Texture and Material switches) is a note for that option in the graph only and is not shown in game; the panel shows the option number (`current / total`). A collapsed switch shows it next to the option pin.
   - `Part`: `Comment` and `Material IDs` (for example `1, 2, 12`, typed by hand). A part made from a material shows `From material <material>`; on compile its slots are looked up again on the current mesh, so it follows changes to the mesh's material assignment, and typing IDs by hand stops following the material. With the node selected, `Details` still lists the preview mesh's slots as checkboxes. A part's `Out` can have several links: one visibility link (a switch option, a group or `Generate`) plus any number of links to Texture Switch `Target` and Material Switch `Slots` inputs; dragging it to another visibility input moves only the visibility link.
   - `Texture Switch` shares its key, variable, option count, initial option and labels with the `Switch` layout. Use `Add part from material...` to group all slots using a material into a new `Part` and connect it to the next free `Target`. Each target accepts one part. Already connected materials are greyed out. Pick a [texture parameter](#texture-parameter-presets) such as `BaseMap`, then select a texture for each option. Leave an option empty to keep the material's own texture.
   - `Material Switch`: the same header as `Switch`, also with `Add part from material...` (the new part connects to the next free `Slots` input). Each option has a label and a material picker (texture and material pickers show thumbnails); an empty option restores the slot's original material (the material on the preview mesh). The `Slots N` inputs on the left take parts only; the slots of all parts are combined.
   - The `Out` of a `Texture Switch` or `Material Switch` connects to `Generate`, a `Group`, or an option of a `Switch` (on an option it only acts while that option is active, and the panel dims it with the parent). They have no option pins, so nothing can hang on them. Like `Switch`, they share state variables by key or variable name, also across kinds (the option count and initial option must match).
   - `Group`: `Comment`. Its inputs grow and shrink by themselves: there is always exactly one free `In N` at the end; connecting the last input adds a new free one, and disconnecting trims surplus free inputs at the end down to one. Free inputs in the middle stay, so the order of the other links never changes.
   - `Generate`: the root of the tree; its inputs follow the same rules as `Group`.
   Every edit on a node can be undone and redone, and the selected node's settings can also be changed in `Details`.
   - Collapse: `Part`, `Switch`, `Texture Switch` and `Material Switch` have a collapse / expand arrow at the right of the title bar. A collapsed node shows only its title, a one-line summary (for example `Key alt 6 · 2 options` or `IDs 10, 11`; a Texture Switch also shows its parameter) and all of its pins (a `Switch` shows its option labels next to the option pins). Links stay as they are, and collapsed nodes can still be connected. The state is saved per node, can be undone and redone, and is kept by copy and paste. Right-clicking a node offers `Collapse` / `Expand` and `Collapse all` / `Expand all`; right-clicking empty space offers `Collapse all` / `Expand all` under `View`.
   - Zoom: the mouse wheel zooms past 1:1 without holding Ctrl, up to 4x; the default is still 1:1.
   - Copy, cut, paste and duplicate (`Ctrl+C` / `Ctrl+X` / `Ctrl+V` / `Ctrl+D`): links between nodes copied together are kept, links to nodes that were not copied are dropped, and the free inputs of `Group` / `Generate` shrink accordingly. Nodes can also be pasted into another `TG_` asset, and pasting can be undone and redone. The `Generate` node cannot be copied.
3. Links: the `Out` of a part or switch connects to a switch option, a group or `Generate`. A switch or group output has one link; connecting it again replaces the old link. Loops are not allowed. Nodes that do not reach `Generate` are ignored.
4. Click `Compile` on the toolbar. The graph is turned into a condition model and checked (switches with the same key share a variable and must have the same option count and initial option, a material ID can only be in one visible part, keys must be recognized, and so on). Errors are listed in the `Result` panel and the nodes are selected; otherwise the generator writes the Animation Blueprint and, by default, saves both Blueprints.
5. Rescan and regenerate the panel with SP Panel System; every state variable of the tree becomes one row.

Slot names and `Refresh`: Material IDs are slot indices, so adding or removing a material slot on the mesh shifts every later index. Whenever a part's IDs are picked (typed, ticked in the slot list, by material or with `Add part from material...`), the part also records the preview mesh's slot name of each ID; the node shows them as `Slots: ...` and `Details` lists them under `Slot Names`. After changing the mesh's slots, click `Refresh` next to `Compile`: every part's IDs are looked up again by slot name and moved to the slot's new index, and the `Result` panel lists each change, for example `Part 10: ID 10 -> 11 (slot sleeve)`. A slot name that is no longer on the mesh, or that several slots share, keeps its ID, is reported and its part is selected. For parts without stored slot names; `Refresh` binds them to the slots their IDs point at now and lists `ID -> slot` so the binding can be checked. The whole refresh is one undoable step. `Compile` runs the same check without changing anything: when an ID has moved, or a slot name is missing or shared, it generates nothing and asks for `Refresh` first. The generated Animation Blueprint still uses the IDs as compiled.

The generator entry point `FSPBlueprintToggleGenerator::GenerateNestedVisibility` (condition model `FSPNestedToggleGraph`: switches with a `Kind` of visibility, texture or material, parts, and each slot's original material in `SlotMaterialPaths`) can also be called directly.

- Switches with the same key share one state variable (typing the same variable name does the same) and change together; their option count and initial option must match, otherwise compile fails and names the nodes. Without a variable name, the variable is named after the key as `<Tree Name>_<Key>` (for example `Typhoeus_Alt_Six`); naming one node of a group is enough.
- A material ID can only be shown through one path / one part; otherwise compile fails and names both parts. Empty options can be anywhere and need no special marking.
- Keys use the existing key parser (plain keys, symbol keys, `ctrl/shift/alt` combinations); hold is not supported.
- What is generated: one AnimBP int variable and one SaveGame variable per state variable (save slot `<variable> <character name>`); a `SPN_Apply_<name>` custom event that calls `ShowMaterialSection` with each part's AND condition and leaves IDs outside the graph alone; in `BlueprintUpdateAnimation`, one block per variable: `WasInputKeyJustPressed && WasRecentlyRendered -> (var+1)%N -> save -> Apply`, without checking parent conditions. Initialization reads every save (writes the initial option when there is none, clamps out-of-range values) and finally runs Apply once.
- The whole tree is one managed region, replaced by name as a whole and never appended. Its comment box reads `SP Toggle Tree - <name>;Apply=SPN_Apply_<name>;Switch=<variable>,<key>,<option count>,<parent variable>,<parent option>,<label>,<option labels|...>,<empty options>`. `<label>` is the state variable name, no longer the `Comment`. Without a parent the parent variable is empty and the parent option is -1. Unnamed empty options have empty labels; the option labels are written for older panels, and SP Panel System displays the option number. `<empty options>` has one character per option, `1` meaning nothing hangs on that option; the panel uses it to show a switch with two options, exactly one of them empty, as an `ON/OFF` switch.
- Texture and Material switches: the same `SPN_Apply_<name>` computes materials first, then textures, then visibility, so one material ID can be shown or hidden, get another texture and get another material at the same time. Only slots that a Texture or Material switch acts on are set with `SetMaterial`; other slots are not touched. For each such slot: start from the original material (read from the preview mesh at compile time); an active `Material Switch` replaces it with its current option's material; then, for each texture material (the material the `Part` was made from, or the slot's original material for a hand-typed part), only while the slot currently shows that material, the slot's own MID (created with `CreateDynamicMaterialInstance` the first time and reused afterwards) first gets the parameter set back to the material's own texture, then the current option's texture, and the slot is set to the MID; otherwise the slot is set to its current material. The working variables are `SPN_<name>_Base<slot>` and `SPN_<name>_MID<slot>_<index>`; unused ones are removed when the tree is compiled again.
- Conflicts: compile fails and selects the nodes when one slot is acted on by two `Material Switch` nodes that can be active at the same time, or one parameter of one slot (of the same material) by two `Texture Switch` nodes that can be active at the same time. Two switches hanging on different options of the same variable never act together and are allowed. A parameter missing from a target material, a texture or material that cannot be loaded, or a slot without a material on the preview mesh also fails compile. IDs that are also controlled by the non-graph toggles are not checked.
- Panel: every option of a Texture or Material switch counts as used (`<empty options>` is all zeros), so the panel always shows a cycle button for them; the row is named after the variable, and unnamed options show their number.

Examples:

```text
Material ID(s): 13,20
Material ID(s): 13+20
Material ID(s): 1+2,3+4
Material Slot(s): 12,13
Key: ctrl 6
Key: shift 6
Key: alt 6
```

SaveGame names are derived from the `Anim Variable`:

```text
Save Variable = AnimVariable + Save
Save Slot = AnimVariable + character name
```

## Slot Materials

Click `Slot Materials` in the `Function Switch` row of the main panel.

The tool reads the current AnimBP's preview skeletal mesh and lists every material slot with its ID, slot name and current material. It also scans the character folder from `Settings` recursively and lists its materials and material instances.
Slot names are shown in a larger bold font; when picking a material, the drop-down list and the current selection show material previews, so similarly named materials are easy to tell apart.
`Use checked slots` dims the matching slots on the left to mark them as assigned and clears the current ticks, ready for the next group. The slot list on the left supports Shift range ticking; `Refresh` on the right regenerates the material previews.

Actions:

- `Match Names`: assign each material to the slot with exactly the same name.
- `Add`: add a mapping row, pick a material, and type one or more slot IDs.
- `Use checked slots`: fill the ticked slot IDs on the left into the current mapping row.
- `Apply Mappings`: write all mappings to the skeletal mesh at once.

Example:

```text
Slot IDs: 1,5,15,16,17,18,19,23
Material: MI_player_010_female_cloth_b_Inst2
```

## Material Instance tool

Click `Material Instance` in the `Function Switch` row of the main panel.

1. Choose the `Material` to modify.
2. `Instance Name` defaults to the material name plus `_Inst` and can be changed.
3. Choose the four textures:

   ```text
   BaseColor
   ID_Tex
   LightMap
   NormalMap
   ```

4. Click `Rebuild Material and Create Instance`.

This first deletes every node of the selected material, then creates the required nodes and links again. Do not run it on a material whose existing nodes must be kept.

The tool recreates these material parameter nodes:

| Parameter | Sampler type | Connection |
| --- | --- | --- |
| `BaseColor` | Color | `RGB -> Lerp B` |
| `ID_Tex` | Linear Color | `RGB -> MF_PhongToMetalRoughness.SpecularColor` |
| `LightMap` | Linear Color | `RGB -> MF_PhongToMetalRoughness.AmbientColor` |
| `NormalMap` | Normal | `RGB -> Material Normal` |

It also recreates:

- a black constant into `Lerp A`
- the `DiffuseColorMapWeight` scalar parameter into `Lerp Alpha`
- `Lerp` into `MF_PhongToMetalRoughness.DiffuseColor`
- the value `25` into `MF_PhongToMetalRoughness.Shininess`
- the function's `BaseColor / Metallic / Specular / Roughness` outputs into the matching material inputs

An existing material instance with the same name is updated instead of created again.

## Cooked asset export

Open **Cooked assets** and scan the character folder. The initial cooked source is `Saved/Cooked/Windows/<Project>/Content/ArtRes/CharRes/Hero`. Select the assets and an output directory. Export preserves the relative paths and copies each available `.uasset`, `.uexp`, `.ubulk` and `.uptnl` sidecar.

When you export an Animation Blueprint that references its generated `BP_SPClock_<AnimBP>`, the exporter includes the clock even if you saved your selection before generating it. If the cooked clock is missing, the exporter asks you to cook it and refresh the list.

To launch a packager after copying the files, enter or browse for its executable and select **Export and package**. The executable is initially empty. The editor saves it as `PackagerExecutable` in the `SPBlueprintToggleTool.CookedAssetExporter` section of the per-project editor settings. **Overwrite existing files** and **Open output directory after export** control the copy and folder-opening behavior.
