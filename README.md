# SP Blueprint Toggle Tool

Build character appearance controls for SilverPalace in Unreal Editor. Bind keys to outfit parts, materials and textures, save your choices, and keep them in sync across the open world, team preview and supported real-time dialogue scenes.

**[Download v1.1.7 for Win64](https://github.com/loyal37/SP-mod-tools/releases/download/v1.1.7/SPBlueprintToggleTool-1.1.7-UE5.4-Win64.zip)** · [Release notes](https://github.com/loyal37/SP-mod-tools/releases/tag/v1.1.7) · [Full plugin guide](SPBlueprintToggleTool/README.md)

## Install

The prebuilt plugin targets **Unreal Engine 5.4.4 on Windows x64** (Build ID `33043543`). It uses Unreal Engine's built-in Interchange plugin.

1. Close Unreal Editor and download the Win64 ZIP from the release.
2. Extract the `SPBlueprintToggleTool` folder into `<Project>/Plugins/SP mod tools/`. When upgrading, replace the previous plugin folder.
3. Open the project, go to **Edit > Plugins**, enable **SP Blueprint Toggle Tool**, and restart the editor.
4. Open **Tools > SP Blueprint Toggle Tool**.

The plugin descriptor should be at `<Project>/Plugins/SP mod tools/SPBlueprintToggleTool/SPBlueprintToggleTool.uplugin`. If your editor reports a build mismatch, rebuild the plugin from source with the Win64 C++ toolchain for your engine build.

## Upgrade an existing character

### Restore companion outfits

Version 1.1.9 adds [outfit recovery for following companions](SPBlueprintToggleTool/README.md#following-companions). Recompile the **Toggle Tree** or regenerate standalone switches, save the Animation Blueprint and recook it. Companions use their own saved choices even when the original playable character leaves the party.

### Sync the player and scene NPCs

With the 1.1.8 plugin, compile the character's **Toggle Tree** or regenerate its standalone switches, then save and recook the Animation Blueprint. Visible [scene NPCs](SPBlueprintToggleTool/README.md#scene-npcs) with the same body mesh follow the player's outfit and material choices. Keep the existing clock and SaveGame Blueprints in the mod. An unchanged 1.1.7 panel can stay in place.

### Keep outfits in sync during dialogue

Version **1.1.7** adds [outfit controls for real-time dialogue](SPBlueprintToggleTool/README.md#real-time-dialogue). Existing mods need to be regenerated and cooked once to pick up the new logic.

1. Check the Animation Blueprint's preview mesh. Recompile the character's **Toggle Tree** or regenerate its standalone switches.
2. For optional on-screen controls during dialogue, use **SP Panel System 1.0.1** or later. Rescan and regenerate the panel **after** compiling the switches. Keyboard toggles work without the separate panel plugin.
3. Choose **Save All**. Cook and package the updated Animation Blueprint, the new `BP_SPClock_<AnimBP>` Blueprint and the character's SaveGame Blueprint. Include the widget and interface if you use a panel.
4. Control the character in the open world, change an outfit option and enter a real-time dialogue that uses the same body mesh. The scene keeps its original animation and physics.

**Cooked assets** includes the referenced clock automatically when exporting the Animation Blueprint. If the clock is missing, cook it and refresh the asset list.

### Upgrade older visibility rules

To pick up the body visibility fix from **v1.1.6**, open **Slot Visibility**, keep your current rules and click **Apply**. Save the Animation Blueprint, recook it and include it in your mod. You can keep your custom slot names. Use **Show all** only if you want to replace every slot rule, including **Always hide**.

If you are upgrading from a version earlier than v1.1.3, compile each affected **Toggle Tree** once to refresh slot visibility and repair missing panel click connections. If you moved a part between options or changed the option layout, rescan and regenerate its SP panel so the ON/OFF direction matches. Save and recook any changed Blueprints.

The **formation preview fix** introduced in v1.1.2 is applied automatically with slot visibility rules. If a character works in the open world but its body disappears in the team preview, open **Slot Visibility**, keep the existing rules, and click **Apply**. Save the Animation Blueprint, recook it, and include it in the updated mod.

The fix runs once per `SPPresentalRole` animation instance. It waits 0.1 seconds and enables post-processing only if the same instance is still attached and disabled. All managed slots share this step. **Reset all** followed by **Apply** removes the rules and the fix together.

## Set up a character

1. In **Settings**, select the character folder and its Animation Blueprint. For a new character, choose **Create AnimBP + SaveGame and bind Skeletal Mesh**.
2. Check that the Animation Blueprint previews the intended mesh and that the mesh uses it as its **Post Process Anim Blueprint**.
3. For keyboard control, select a SaveGame Blueprint and generate a **Material visibility** switch or compile a **Toggle Tree** for the target material IDs.
4. Open **Slot Visibility**, choose a mode for each slot, and click **Apply**. Give each managed slot a unique name.
5. Save the changed assets. Cook the mesh and Animation Blueprint along with the SaveGame Blueprint and any generated `BP_SPClock_<AnimBP>`. Use **Cooked assets** to export the files for packaging.

| Slot mode | When to use it |
| --- | --- |
| Game | Leave the slot under its existing game and toggle logic. |
| Always show | Restore a slot whenever it becomes hidden, even after a key press. |
| Always hide | Hide a slot whenever it becomes visible. |
| Follow toggle | Keep the slot in sync with a generated key switch or the full path through a toggle tree. |

Click **Show all** to set every slot in one step. Slots with a generated visibility switch or a conditional tree part use **Follow toggle**. All other slots use **Always show**. Review the choices, adjust any exceptions and click **Apply**. The [slot visibility guide](SPBlueprintToggleTool/README.md#slot-visibility) explains how these choices update when you edit a switch.

If the game hides the entire body while the face or hair remains visible, the generated Animation Blueprint can restore the main mesh when at least one managed slot should be visible. See [character body visibility](SPBlueprintToggleTool/README.md#character-body-visibility) for the conditions and limitations.

For a part that starts hidden, connect it to Option 2 in a **Toggle Tree** and select an empty Option 1 as the initial option. A saved character state takes precedence over that initial option.

Compiling the tree also reconnects existing SP panel buttons to their key handlers when the panel row and variable match. If you change the option layout, rescan and regenerate the panel so its labels and ON/OFF direction match the tree.

## More tools

| Task | Guide |
| --- | --- |
| Cycle groups of material sections with a single key | [Material group cycles](SPBlueprintToggleTool/README.md#material-group-cycles) |
| Build nested switches for outfit variations | [Toggle Tree](SPBlueprintToggleTool/README.md#toggle-tree) |
| Assign materials to multiple mesh slots | [Slot Materials](SPBlueprintToggleTool/README.md#slot-materials) |
| Build a material instance from four textures | [Material Instance](SPBlueprintToggleTool/README.md#material-instance-tool) |
| Adjust LightMap and ID texture channels | [RGB channel tuner](SPBlueprintToggleTool/README.md#rgb-channel-tuner) |
| Export cooked assets with their folder structure | [Cooked asset export](SPBlueprintToggleTool/README.md#cooked-asset-export) |
| Automate editor tasks with Python | [Script library](SPBlueprintToggleTool/README.md#script-library) |
