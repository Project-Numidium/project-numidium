if (NOT DEFINED NUMIDIUM_RESOURCES_ROOT)
    return()
endif()

set(BUILTIN_DATA_FILES
    textures/numidium_map_color_palette.dds
    textures/numidium_menu_scroll_down.dds
    textures/numidium_menu_scroll_up.dds
    textures/numidium_menu_scroll_left.dds
    textures/numidium_menu_scroll_right.dds
    textures/numidium_menu_scroll_center_h.dds
    textures/numidium_menu_scroll_center_v.dds
    textures/numidium_menu_icon_active.dds
    textures/numidium_mouse_emulation_cursor.dds
    textures/numidium_psx_button_circle.dds
    textures/numidium_psx_button_dpad.dds
    textures/numidium_psx_button_square.dds
    textures/numidium_psx_button_triangle.dds
    textures/numidium_psx_button_x.dds
    textures/numidium_steam_button_a.dds
    textures/numidium_steam_button_b.dds
    textures/numidium_steam_button_dpad.dds
    textures/numidium_steam_button_l1.dds
    textures/numidium_steam_button_l2.dds
    textures/numidium_steam_button_l3.dds
    textures/numidium_steam_button_lstick.dds
    textures/numidium_steam_button_menu.dds
    textures/numidium_steam_button_r1.dds
    textures/numidium_steam_button_r2.dds
    textures/numidium_steam_button_r3.dds
    textures/numidium_steam_button_rstick.dds
    textures/numidium_steam_button_view.dds
    textures/numidium_steam_button_x.dds
    textures/numidium_steam_button_y.dds
    textures/numidium_switch_button_l.dds
    textures/numidium_switch_button_r.dds
    textures/numidium_switch_button_zl.dds
    textures/numidium_switch_button_zr.dds
    textures/numidium_xbox_button_lb.dds
    textures/numidium_xbox_button_lt.dds
    textures/numidium_xbox_button_rb.dds
    textures/numidium_xbox_button_rt.dds
    textures/numidium/water_nm.png

    fonts/DejaVuFontLicense.txt
    fonts/DejaVuLGCSansMono.ttf
    fonts/DejaVuLGCSansMono.nfont
    fonts/DemonicLetters.ttf
    fonts/DemonicLetters.nfont
    fonts/DemonicLettersFontLicense.txt
    fonts/MysticCards.ttf
    fonts/MysticCards.nfont
    fonts/MysticCardsFontLicense.txt

    # Default animation blending config
    animations/animation-config.yaml

    # Month names and date formatting
    l10n/Calendar/de.yaml
    l10n/Calendar/en.yaml
    l10n/Calendar/ru.yaml
    l10n/Calendar/sv.yaml
    l10n/Calendar/pl.yaml

    # Generic UI messages that can be reused by mods
    l10n/Interface/de.yaml
    l10n/Interface/en.yaml
    l10n/LuaV2Title/en.yaml
    l10n/Interface/ru.yaml
    l10n/Interface/sv.yaml
    l10n/Interface/fr.yaml
    l10n/Interface/pl.yaml

    # L10n for scripts/numidium
    l10n/NumidiumCamera/de.yaml
    l10n/NumidiumCamera/en.yaml
    l10n/NumidiumCamera/ru.yaml
    l10n/NumidiumCamera/sv.yaml
    l10n/NumidiumCamera/fr.yaml
    l10n/NumidiumCamera/pl.yaml

    l10n/NumidiumCombat/de.yaml
    l10n/NumidiumCombat/en.yaml
    l10n/NumidiumCombat/fr.yaml
    l10n/NumidiumCombat/ru.yaml
    l10n/NumidiumCombat/sv.yaml
    l10n/NumidiumCombat/pl.yaml

    l10n/NumidiumControls/de.yaml
    l10n/NumidiumControls/en.yaml
    l10n/NumidiumControls/fr.yaml
    l10n/NumidiumControls/ru.yaml
    l10n/NumidiumControls/sv.yaml
    l10n/NumidiumControls/pl.yaml

    # L10n for Numidium menus and non-game-specific messages
    l10n/NumidiumEngine/de.yaml
    l10n/NumidiumEngine/en.yaml
    l10n/NumidiumEngine/ru.yaml
    l10n/NumidiumEngine/sv.yaml
    l10n/NumidiumEngine/fr.yaml
    l10n/NumidiumEngine/pl.yaml

    # L10n for music system
    l10n/NumidiumMusic/de.yaml
    l10n/NumidiumMusic/en.yaml
    l10n/NumidiumMusic/ru.yaml
    l10n/NumidiumMusic/sv.yaml
    l10n/NumidiumMusic/fr.yaml
    l10n/NumidiumMusic/pl.yaml

    # L10n for post-processing HUD and built-in shaders
    l10n/NumidiumShaders/de.yaml
    l10n/NumidiumShaders/en.yaml
    l10n/NumidiumShaders/ru.yaml
    l10n/NumidiumShaders/sv.yaml
    l10n/NumidiumShaders/fr.yaml
    l10n/NumidiumShaders/pl.yaml

    numidium_aux/util.lua
    numidium_aux/time.lua
    numidium_aux/calendar.lua
    numidium_aux/calendarconfig.lua
    numidium_aux/ui.lua

    builtin.nscripts
    scripts/numidium-v2/controls.v2.lua
    scripts/numidium-v2/world_ui.v2.lua
    scripts/numidium-v2/morrowind/music.lua
    scripts/numidium-v2/morrowind/combat_feedback.lua
    scripts/numidium-v2/morrowind/projectile_visuals.lua
    scripts/numidium-v2/morrowind/activation_sounds.lua
    scripts/numidium-v2/morrowind/magic_rules.lua
    scripts/numidium-v2/morrowind/level_rules.lua
    scripts/numidium-v2/morrowind/barter_stock.lua
    scripts/numidium-v2/morrowind/weather_controller.lua
    scripts/numidium-v2/morrowind/lanterns.lua
    scripts/numidium-v2/morrowind/weather_lighting.lua
    scripts/numidium-v2/morrowind/map_controller.lua
    scripts/numidium-v2/morrowind/item_sounds.lua
    scripts/numidium-v2/morrowind/item_properties.lua
    scripts/numidium-v2/morrowind/ownership.lua
    scripts/numidium-v2/morrowind/equipment.lua
    scripts/numidium-v2/morrowind/placement.lua
    scripts/numidium-v2/morrowind/animation_controller.lua
    scripts/numidium-v2/morrowind/magic_visuals.lua
    scripts/numidium-v2/morrowind/ui/console.lua
    scripts/numidium-v2/morrowind/ui/dialogue.lua
    scripts/numidium-v2/morrowind/ui/rest_dialog.lua
    scripts/numidium-v2/morrowind/ui/jail_dialog.lua
    scripts/numidium-v2/morrowind/ui/level_up.lua
    scripts/numidium-v2/morrowind/ui/conversation/persuasion.lua
    scripts/numidium-v2/morrowind/ui/conversation/barter.lua
    scripts/numidium-v2/morrowind/ui/conversation/service_list.lua
    scripts/numidium-v2/morrowind/ui/conversation/enchanting.lua
    scripts/numidium-v2/morrowind/ui/conversation/spellmaking.lua
    scripts/numidium-v2/morrowind/ui/conversation/effect_editor.lua
    scripts/numidium-v2/morrowind/ui/conversation/window.lua
    scripts/numidium-v2/morrowind/ui/conversation/text.lua
    scripts/numidium-v2/morrowind/ui/conversation/topics.lua
    scripts/numidium-v2/private_pages.lua
    scripts/numidium-v2/morrowind/ui/journal.lua
    scripts/numidium-v2/morrowind/ui/reader/document.lua
    scripts/numidium-v2/morrowind/ui/reader/reader.lua
    scripts/numidium-v2/morrowind/ui/message_prompt.lua
    scripts/numidium-v2/morrowind/ui/race_dialog.lua
    scripts/numidium-v2/morrowind/ui/birthsign_dialog.lua
    scripts/numidium-v2/morrowind/ui/review_dialog.lua
    scripts/numidium-v2/morrowind/ui/components/stat_bar.lua
    scripts/numidium-v2/morrowind/ui/components/time_progress.lua
    scripts/numidium-v2/morrowind/ui/record_picker.lua
    scripts/numidium-v2/morrowind/ui/spell_effect.lua
    scripts/numidium-v2/morrowind/ui/tooltips/debug.lua
    scripts/numidium-v2/morrowind/ui/tooltips/description.lua
    scripts/numidium-v2/morrowind/ui/tooltips/item.lua
    scripts/numidium-v2/morrowind/ui/tooltips/magic.lua
    scripts/numidium-v2/morrowind/ui/tooltips/view.lua
    scripts/numidium-v2/morrowind/ui/tooltips/world.lua
    scripts/numidium-v2/morrowind/ui/class/dialog.lua
    scripts/numidium-v2/morrowind/ui/class/form.lua
    scripts/numidium-v2/morrowind/ui/class/generation.lua
    scripts/numidium-v2/morrowind/ui/class/interview.lua
    scripts/numidium-v2/morrowind/ui/class/picker.lua
    scripts/numidium-v2/morrowind/ui/class/presets.lua
    scripts/numidium-v2/morrowind/ui/class/stats.lua
    scripts/numidium-v2/morrowind/ui/class/tooltip.lua
    scripts/numidium-v2/morrowind/ui/message_stack.lua
    scripts/numidium-v2/game.lua
    scripts/numidium-v2/oblivion/player_controls.lua
    scripts/numidium-v2/oblivion/movement_speed.lua
    scripts/numidium-v2/oblivion/session.lua
    scripts/numidium-v2/oblivion/startup.lua
    scripts/numidium-v2/oblivion/ui/components/artwork.lua
    scripts/numidium-v2/oblivion/ui/components/button.lua
    scripts/numidium-v2/oblivion/ui/components/confirmation.lua
    scripts/numidium-v2/oblivion/ui/components/choices.lua
    scripts/numidium-v2/oblivion/ui/saves.lua
    scripts/numidium-v2/oblivion/ui/multiplayer.lua
    scripts/numidium-v2/oblivion/ui/dialogue.lua
    scripts/numidium-v2/oblivion/ui/hud.lua
    scripts/numidium-v2/oblivion/ui/status_strip.lua
    scripts/numidium-v2/oblivion/appearance.lua
    scripts/numidium-v2/oblivion/ui/components/selector.lua
    scripts/numidium-v2/oblivion/ui/components/slider.lua
    scripts/numidium-v2/oblivion/ui/components/text_input.lua
    scripts/numidium-v2/oblivion/ui/components/scroll_bar.lua
    scripts/numidium-v2/oblivion/ui/character_creation.lua
    scripts/numidium-v2/oblivion/speech.lua
    scripts/numidium-v2/oblivion/ui/interaction.lua
    scripts/numidium-v2/oblivion/ui/quest_notice.lua
    scripts/numidium-v2/oblivion/ui/pause_menu.lua
    scripts/numidium-v2/oblivion/ui/theme.lua
    scripts/numidium-v2/oblivion/ui/title_screen.lua
    scripts/numidium-v2/oblivion/ui/title_actions.lua
    scripts/numidium-v2/ui/video_sequence.lua
    scripts/numidium-v2/morrowind/camera.lua
    scripts/numidium-v2/morrowind/cell_names.lua
    scripts/numidium-v2/morrowind/keywords.lua
    scripts/numidium-v2/morrowind/player_controls.lua
    scripts/numidium-v2/morrowind/startup.lua
    scripts/numidium-v2/morrowind/ui/inventory/alchemy.lua
    scripts/numidium-v2/morrowind/ui/inventory/controller.lua
    scripts/numidium-v2/morrowind/ui/inventory/controls.lua
    scripts/numidium-v2/morrowind/ui/inventory/item_list.lua
    scripts/numidium-v2/morrowind/ui/inventory/item_slot.lua
    scripts/numidium-v2/morrowind/ui/inventory/quantity.lua
    scripts/numidium-v2/morrowind/ui/inventory/item_picker.lua
    scripts/numidium-v2/morrowind/ui/inventory/repair.lua
    scripts/numidium-v2/morrowind/ui/inventory/feedback.lua
    scripts/numidium-v2/morrowind/ui/inventory/paper_doll.lua
    scripts/numidium-v2/morrowind/ui/inventory/panel_layout.lua
    scripts/numidium-v2/morrowind/ui/inventory/stats.lua
    scripts/numidium-v2/morrowind/ui/components/active_effects.lua
    scripts/numidium-v2/morrowind/ui/hud/controller.lua
    scripts/numidium-v2/morrowind/ui/hud/hit_fader.lua
    scripts/numidium-v2/morrowind/ui/hud/minimap.lua
    scripts/numidium-v2/morrowind/ui/hud/vitals.lua
    scripts/numidium-v2/morrowind/ui/hud/equipment_slot.lua
    scripts/numidium-v2/morrowind/ui/hud/weapon.lua
    scripts/numidium-v2/morrowind/ui/hud/magic.lua
    scripts/numidium-v2/morrowind/ui/hud/sneak.lua
    scripts/numidium-v2/morrowind/ui/hud/enemy_health.lua
    scripts/numidium-v2/morrowind/ui/hud/selection_name.lua
    scripts/numidium-v2/morrowind/ui/hud/bottom_left.lua
    scripts/numidium-v2/morrowind/ui/inventory/magic.lua
    scripts/numidium-v2/morrowind/ui/inventory/map.lua
    scripts/numidium-v2/morrowind/ui/map/canvas.lua
    scripts/numidium-v2/morrowind/ui/map/marker.lua
    scripts/numidium-v2/morrowind/ui/inventory/windows.lua
    scripts/numidium-v2/morrowind/ui/components/border.lua
    scripts/numidium-v2/morrowind/ui/components/box.lua
    scripts/numidium-v2/morrowind/ui/components/button.lua
    scripts/numidium-v2/morrowind/ui/components/cursors.lua
    scripts/numidium-v2/morrowind/ui/components/dropdown.lua
    scripts/numidium-v2/morrowind/ui/components/dropdown_button.lua
    scripts/numidium-v2/morrowind/ui/components/font_color.lua
    scripts/numidium-v2/morrowind/ui/components/image.lua
    scripts/numidium-v2/morrowind/ui/components/label.lua
    scripts/numidium-v2/morrowind/ui/components/list_item.lua
    scripts/numidium-v2/morrowind/ui/components/message_box.lua
    scripts/numidium-v2/morrowind/ui/components/tooltip.lua
    scripts/numidium-v2/morrowind/ui/components/message_modal.lua
    scripts/numidium-v2/morrowind/ui/components/panel.lua
    scripts/numidium-v2/morrowind/ui/components/scroll_bar.lua
    scripts/numidium-v2/morrowind/ui/components/scroll_panel.lua
    scripts/numidium-v2/morrowind/ui/components/slider.lua
    scripts/numidium-v2/morrowind/ui/components/textures.lua
    scripts/numidium-v2/morrowind/ui/components/themed_text_button.lua
    scripts/numidium-v2/morrowind/ui/components/titled_window.lua
    scripts/numidium-v2/morrowind/ui/components/window_drag.lua
    scripts/numidium-v2/morrowind/ui/dialogs.lua
    scripts/numidium-v2/morrowind/ui/load_game/dialog.lua
    scripts/numidium-v2/morrowind/ui/options/audio_settings.lua
    scripts/numidium-v2/morrowind/ui/options/controls_settings.lua
    scripts/numidium-v2/morrowind/ui/options/language_settings.lua
    scripts/numidium-v2/morrowind/ui/options/preferences_settings.lua
    scripts/numidium-v2/morrowind/ui/options/gameplay_settings.lua
    scripts/numidium-v2/morrowind/ui/options/setting_toggle.lua
    scripts/numidium-v2/morrowind/ui/options/scripts_settings.lua
    scripts/numidium-v2/morrowind/ui/options/settings_shell.lua
    scripts/numidium-v2/morrowind/ui/options/video_settings.lua
    scripts/numidium-v2/morrowind/ui/save_game/dialog.lua
    scripts/numidium-v2/morrowind/ui/components/confirmation.lua
    scripts/numidium-v2/morrowind/ui/save_games/compatibility.lua
    scripts/numidium-v2/morrowind/ui/save_games/controls.lua
    scripts/numidium-v2/morrowind/ui/save_games/list.lua
    scripts/numidium-v2/morrowind/ui/save_games/preview.lua
    scripts/numidium-v2/morrowind/ui/constants.lua
    scripts/numidium-v2/morrowind/ui/theme.lua
    scripts/numidium-v2/morrowind/ui/window_layouts.lua
    scripts/numidium-v2/ui/multiplayer.lua
    scripts/numidium-v2/pause.v2.lua
    scripts/numidium-v2/morrowind/ui/multiplayer/controls.lua
    scripts/numidium-v2/morrowind/ui/multiplayer/menu.lua
    scripts/numidium-v2/morrowind/ui/multiplayer/host.lua
    scripts/numidium-v2/morrowind/ui/multiplayer/join.lua
    scripts/numidium-v2/morrowind/ui/multiplayer/characters.lua
    scripts/numidium-v2/morrowind/ui/multiplayer/session.lua
    scripts/numidium-v2/morrowind/ui/multiplayer/dialogs.lua
    scripts/numidium-v2/morrowind/ui/pause_actions.lua
    scripts/numidium-v2/morrowind/ui/pause_menu.lua
    scripts/numidium-v2/morrowind/ui/menu_button.lua
    scripts/numidium-v2/morrowind/ui/title_actions.lua
    scripts/numidium-v2/morrowind/ui/title_screen.lua
    scripts/numidium-v2/signal.lua
    scripts/numidium-v2/loading.v2.lua
    scripts/numidium-v2/morrowind/ui/loading_screen.lua
    scripts/numidium-v2/diagnostics.v2.lua
    scripts/numidium-v2/ui/diagnostics.lua
    scripts/numidium-v2/shaders.v2.lua
    scripts/numidium-v2/ui/shaders.lua
    scripts/numidium-v2/ui/shader_profiles.lua
    scripts/numidium-v2/startup.v2.lua
    scripts/numidium-v2/ui/components/button.lua
    scripts/numidium-v2/ui/components/text.lua
    scripts/numidium-v2/ui/components/text_button.lua
    scripts/numidium-v2/ui/layout.lua
    scripts/numidium-v2/ui/title_column.lua
    scripts/numidium-v2/ui/title_menu.lua

    scripts/numidium/activationhandlers.lua
    scripts/numidium/ai.lua
    scripts/numidium/camera/camera.lua
    scripts/numidium/camera/settings.lua
    scripts/numidium/combat/interface_global.lua
    scripts/numidium/combat/interface_local.lua
    scripts/numidium/mechanics/actorcontroller.lua
    scripts/numidium/mechanics/animationcontroller.lua
    scripts/numidium/mechanics/globalcontroller.lua
    scripts/numidium/mechanics/playercontroller.lua
    scripts/numidium/mechanics/projectiles.lua
    scripts/numidium/settings/menu.lua
    scripts/numidium/music/actor.lua
    scripts/numidium/settings/player.lua
    scripts/numidium/settings/global.lua
    scripts/numidium/settings/common.lua
    scripts/numidium/settings/renderers.lua
    scripts/numidium/spellcasting/interface_global.lua
    scripts/numidium/spellcasting/interface_local.lua
    scripts/numidium/mwui/constants.lua
    scripts/numidium/mwui/borders.lua
    scripts/numidium/mwui/filters.lua
    scripts/numidium/mwui/text.lua
    scripts/numidium/mwui/textEdit.lua
    scripts/numidium/mwui/space.lua
    scripts/numidium/mwui/init.lua
    scripts/numidium/skillhandlers.lua
    scripts/numidium/crimes.lua
    scripts/numidium/ui.lua
    scripts/numidium/cursors.lua
    scripts/numidium/usehandlers.lua
    scripts/numidium/worldeventhandlers.lua
    scripts/numidium/input/button.lua
    scripts/numidium/input/settings.lua
    scripts/numidium/input/playercontrols.lua
    scripts/numidium/input/actionbindings.lua
    scripts/numidium/input/smoothmovement.lua
    scripts/numidium/input/gamepadcontrols.lua
    
    shaders/effects/vignette.nfx
    shaders/effects/balance.nfx
    shaders/adjustments.nfx
    shaders/bloomlinear.nfx
    shaders/debug.nfx
    shaders/internal_distortion.nfx

    mygui/core.skin
    mygui/core.xml
    mygui/core_layouteditor.xml
    mygui/numidium_alchemy_window.layout
    mygui/numidium_book.layout
    mygui/numidium_box.skin.xml
    mygui/numidium_button.skin.xml
    mygui/numidium_chargen_birth.layout
    mygui/numidium_chargen_class_description.layout
    mygui/numidium_chargen_class.layout
    mygui/numidium_chargen_create_class.layout
    mygui/numidium_chargen_generate_class_result.layout
    mygui/numidium_chargen_race.layout
    mygui/numidium_chargen_review.layout
    mygui/numidium_chargen_select_attribute.layout
    mygui/numidium_chargen_select_skill.layout
    mygui/numidium_chargen_select_specialization.layout
    mygui/numidium_confirmation_dialog.layout
    mygui/numidium_container_window.layout
    mygui/numidium_controllerbuttons.layout
    mygui/numidium_count_window.layout
    mygui/numidium_dialogue_window.layout
    mygui/numidium_dialogue_window.skin.xml
    mygui/numidium_edit.skin.xml
    mygui/numidium_hud_box.skin.xml
    mygui/numidium_hud_energybar.skin.xml
    mygui/numidium_hud.layout
    mygui/numidium_infobox.layout
    mygui/numidium_interactive_messagebox.layout
    mygui/numidium_interactive_messagebox_notransp.layout
    mygui/numidium_inventory_tabs.layout
    mygui/numidium_inventory_window.layout
    mygui/numidium_journal.skin.xml
    mygui/numidium_layers.xml
    mygui/numidium_lua.xml
    mygui/numidium_list.skin.xml
    mygui/numidium_map_window.skin.xml
    mygui/numidium_messagebox.layout
    mygui/numidium_pointer.xml
    mygui/numidium_progress.skin.xml
    mygui/numidium_resources.xml
    mygui/numidium_scroll.layout
    mygui/numidium_scroll.skin.xml
    mygui/numidium_settings.xml
    mygui/numidium_spell_window.layout
    mygui/numidium_stats_window.layout
    mygui/numidium_text_input.layout
    mygui/numidium_text.skin.xml
    mygui/numidium_tooltips.layout
    mygui/numidium_trade_window.layout
    mygui/numidium_spell_buying_window.layout
    mygui/numidium_windows.skin.xml
    mygui/numidium_quickkeys_menu.layout
    mygui/numidium_quickkeys_menu_assign.layout
    mygui/numidium_itemselection_dialog.layout
    mygui/numidium_magicselection_dialog.layout
    mygui/numidium_spell_buying_window.layout
    mygui/numidium_levelup_dialog.layout
    mygui/numidium_training_progressbar.layout
    mygui/numidium_spellcreation_dialog.layout
    mygui/numidium_edit_effect.layout
    mygui/numidium_enchanting_dialog.layout
    mygui/numidium_trainingwindow.layout
    mygui/numidium_travel_window.layout
    mygui/numidium_persuasion_dialog.layout
    mygui/numidium_merchantrepair.layout
    mygui/numidium_repair.layout
    mygui/numidium_companion_window.layout
    mygui/numidium_recharge_dialog.layout
    mygui/numidium_screen_fader.layout
    mygui/numidium_debug_window.layout
    mygui/numidium_debug_window.skin.xml
    mygui/numidium_postprocessor_hud.layout
    mygui/numidium_postprocessor_hud.skin.xml
    mygui/numidium_jail_screen.layout
    mygui/NumidiumResourcePlugin.xml
    mygui/skins.xml
)

# Trusted policy modules are loaded directly by the client and dedicated server.
# Keep them out of user script discovery and the saved content fingerprint.
file(GLOB SESSION_POLICIES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "scripts/numidium-v2/session_registry.lua" "scripts/numidium-v2/*/simulation.lua" "scripts/numidium-v2/*/obscript/*.lua"
    "scripts/numidium-v2/*/skills/*.lua" "scripts/numidium-v2/*/skills/perks/*.lua"
    "scripts/numidium-v2/*/actors.lua" "scripts/numidium-v2/*/equipment.lua"
    "scripts/numidium-v2/*/animation_controller.lua" "scripts/numidium-v2/*/fall_damage.lua")
foreach (f IN LISTS SESSION_POLICIES)
    if (NOT f IN_LIST BUILTIN_DATA_FILES)
        copy_resource_file("${CMAKE_CURRENT_SOURCE_DIR}/${f}" "${NUMIDIUM_RESOURCES_ROOT}" "resources/vfs/${f}")
    endif()
endforeach ()

set(CLIENT_MODULES "")
foreach (f ${BUILTIN_DATA_FILES})
    copy_resource_file("${CMAKE_CURRENT_SOURCE_DIR}/${f}" "${NUMIDIUM_RESOURCES_ROOT}" "resources/vfs/${f}")
    if (f MATCHES "^scripts/numidium-v2/.*[.]lua$" AND NOT f MATCHES "[.]v2[.]lua$")
        string(APPEND CLIENT_MODULES "CLIENT_MODULE: ${f}\n")
    endif()
endforeach (f)

configure_resource_file("${CMAKE_CURRENT_SOURCE_DIR}/world_ui.nscripts.in" "${NUMIDIUM_RESOURCES_ROOT}" "resources/vfs/world_ui.nscripts")
configure_resource_file("${CMAKE_CURRENT_SOURCE_DIR}/client.nscripts.in" "${NUMIDIUM_RESOURCES_ROOT}" "resources/vfs/client.nscripts")
