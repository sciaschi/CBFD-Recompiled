// The settings menu (recompui's config tabs) for the RT64 build.

#include <cctype>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "json/json.hpp"
#include "librecomp/game.hpp"
#include "ultramodern/config.hpp"
#include "recompui/config.h"
#include "recompinput/recompinput.h"
#include "util/file.h"

#include "conker.hpp"

namespace {
    // Cutscene Aspect Ratio (cutscene_aspect.cpp), on the Graphics tab.
    const std::string cutscene_aspect_id = "cutscene_aspect";
    enum class CutsceneAspect : uint32_t { Expand, Original };
    // Show FPS (fps_counter.cpp), on the Graphics tab.
    const std::string show_fps_id = "show_fps";
    enum class ShowFps : uint32_t { Off, On };
    // Overscan Borders (widescreen.cpp, RT64's presentation crop), on the Graphics tab.
    const std::string overscan_borders_id = "overscan_borders";
    enum class OverscanBorders : uint32_t { Hidden, Shown };
    // Conker's Detail (model_detail.cpp, the model the game picks by the camera's distance), on the
    // Graphics tab.
    const std::string conker_detail_id = "conker_detail";
    enum class ConkerDetail : uint32_t { AlwaysHighest, Original };

    void add_graphics_options(recomp::config::Config& config) {
        static const std::vector<recomp::config::ConfigOptionEnumOption> choices = {
            {CutsceneAspect::Expand, "Expand", "Expand"},
            {CutsceneAspect::Original, "Original", "4:3"},
        };
        config.add_enum_option(cutscene_aspect_id, "Cutscene Aspect Ratio",
            "The aspect ratio of cutscenes: story scenes, conversations, B pads' hints and Conker's thoughts, "
            "whenever the game plays one and you can't move. "
            "<recomp-color primary>Expand</recomp-color> shows them as wide as the rest of the game, where characters "
            "waiting for their cue can sometimes be seen beside the original picture. "
            "<recomp-color primary>4:3</recomp-color> shows them as on the N64, with black bars at the sides, "
            "and the game goes on in widescreen after each one.",
            choices, CutsceneAspect::Expand);
        config.add_option_disable_dependency(cutscene_aspect_id,
            recompui::config::graphics::options::ar_option, ultramodern::renderer::AspectRatio::Original);

        static const std::vector<recomp::config::ConfigOptionEnumOption> fps_choices = {
            {ShowFps::Off, "Off", "Off"},
            {ShowFps::On, "On", "On"},
        };
        config.add_enum_option(show_fps_id, "Show FPS",
            "Shows the frame rate in the top-right corner while playing, to spot slowdowns. "
            "<recomp-color primary>FPS</recomp-color> is the frames drawn to the screen each second (with interpolation, "
            "more than the game makes): a drop there is the PC falling behind. "
            "<recomp-color primary>Game</recomp-color> is the frames the game itself makes, up to 30: a drop there with FPS "
            "steady is the game's own slowdown, as on the N64.",
            fps_choices, ShowFps::Off);

        static const std::vector<recomp::config::ConfigOptionEnumOption> border_choices = {
            {OverscanBorders::Hidden, "Hidden", "Hidden"},
            {OverscanBorders::Shown, "Shown", "Shown"},
        };
        config.add_enum_option(overscan_borders_id, "Overscan Borders",
            "The game leaves a thin black border at the left and right of its picture, which a TV's overscan hid. "
            "<recomp-color primary>Hidden</recomp-color> zooms the picture in just enough to push it off the screen, "
            "the same amount both ways so nothing is stretched (a sliver of the top and bottom goes with it). "
            "<recomp-color primary>Shown</recomp-color> shows the whole picture, border and all.",
            border_choices, OverscanBorders::Hidden);
        static const std::vector<recomp::config::ConfigOptionEnumOption> detail_choices = {
            {ConkerDetail::AlwaysHighest, "AlwaysHighest", "Always Highest"},
            {ConkerDetail::Original, "Original", "Original"},
        };
        config.add_enum_option(conker_detail_id, "Conker's Detail",
            "Characters have a few models, from the most detailed down, and the game picks one by how far the "
            "camera is, and whether they're moving. "
            "<recomp-color primary>Always Highest</recomp-color> keeps Conker on his most detailed model, so it no "
            "longer swaps as the camera pulls back or as he starts and stops walking. Multiplayer is left as it was. "
            "<recomp-color primary>Original</recomp-color> lets the game pick, as on the N64.",
            detail_choices, ConkerDetail::AlwaysHighest);
    }

    // Settings moved to another tab keep their ids, but each tab saves to its own json (<tab id>.json in
    // the config folder): the values saved in the old tab's file are copied into the new tab's, once,
    // before the tabs load them (any the new file has already are left as they are). The old file loses
    // them the next time its tab saves.
    void carry_over(const std::string& from_id, const std::string& to_id, const std::vector<std::string>& keys) {
        const std::filesystem::path folder = recomp::get_config_path();
        const auto read = [](const std::filesystem::path& path) {
            std::ifstream file(path);
            nlohmann::json json = file ? nlohmann::json::parse(file, nullptr, false) : nlohmann::json();
            return json.is_object() ? json : nlohmann::json::object();
        };
        const nlohmann::json from = read(folder / (from_id + ".json"));
        nlohmann::json to = read(folder / (to_id + ".json"));
        bool changed = false;
        for (const std::string& key : keys) {
            if (from.contains(key) && !to.contains(key)) {
                to[key] = from[key];
                changed = true;
            }
        }
        if (changed) {
            std::ofstream file(folder / (to_id + ".json"), std::ios::trunc);
            file << to.dump(4);
        }
    }

    // General: Start Game Directly (issue #133). main reads it before the tabs exist (start_game_directly), from
    // the General tab's file, as the game is started then or the launcher shown.
    const std::string start_directly_option = "start_game_directly";
    enum class StartDirectly : uint32_t { Off, On };

    // General: Walk Speed (issue #208), for the Controls tab's Walk key.
    const std::string walk_speed_option = "walk_speed";
    enum class WalkSpeed : uint32_t { Quarter, Half, ThreeQuarters };
    bool walk_speed_added = false;

    // The tabs the General tab's camera and aiming settings moved to (look_aim.cpp), and the Texture
    // Packs tab's one setting, moved to the end of the Graphics tab.
    const std::string camera_tab_id = "camera";
    const std::string mouse_gyro_tab_id = "mouse_gyro";
    void carry_over_moved_settings() {
        carry_over(recompui::config::general::id, camera_tab_id, {
            "camera_invert_turning", "camera_turn_speed", "stick_free_camera", "camera_field_of_view_degrees",
            "look_stick_response", "look_stick_invert", "aim_reticle", "aim_reticle_size", "aim_swap_sticks", "aim_lock_on" });
        carry_over(recompui::config::general::id, mouse_gyro_tab_id, {
            recompui::config::general::options::mouse_sensitivity, "mouse_turns_camera", "look_mouse_response",
            "look_mouse_invert", recompui::config::general::options::gyro_sensitivity, "look_gyro_response",
            "look_gyro_invert" });
        carry_over("texture_packs", recompui::config::graphics::id, { "texture_pack" });
    }

    void set_control_descriptions() {
        using recompinput::GameInput;
        using recompinput::set_game_input_description;
        const char* stick = "Moves Conker, and moves the cursor in menus.";
        set_game_input_description(GameInput::Y_AXIS_POS, stick);
        set_game_input_description(GameInput::Y_AXIS_NEG, stick);
        set_game_input_description(GameInput::X_AXIS_NEG, stick);
        set_game_input_description(GameInput::X_AXIS_POS, stick);
        set_game_input_description(GameInput::A, "Jumps (press again in the air to hover with the tail), and confirms in menus.");
        set_game_input_description(GameInput::B, "Context-sensitive action: attack with the current weapon, or use a B pad.");
        set_game_input_description(GameInput::Z, "Crouches.");
        set_game_input_description(GameInput::L, "Unused in the main game. Mods may use it.");
        set_game_input_description(GameInput::R, "Centers the camera behind Conker.");
        set_game_input_description(GameInput::START, "Pauses the game and skips some cutscenes.");
        set_game_input_description(GameInput::C_UP, "Enters first-person view.");
        set_game_input_description(GameInput::C_DOWN, "Changes the camera distance.");
        set_game_input_description(GameInput::C_LEFT, "Rotates the camera.");
        set_game_input_description(GameInput::C_RIGHT, "Rotates the camera.");
        const char* dpad = "Unused in the main game. Mods may use it.";
        set_game_input_description(GameInput::DPAD_UP, "Zooms the sniper scope in, with Aiming: Swap Sticks on (the stick walks then). "
            "Otherwise unused in the main game; mods may use it.");
        set_game_input_description(GameInput::DPAD_DOWN, "Zooms the sniper scope out, with Aiming: Swap Sticks on (the stick walks then). "
            "Otherwise unused in the main game; mods may use it.");
        set_game_input_description(GameInput::DPAD_LEFT, dpad);
        set_game_input_description(GameInput::DPAD_RIGHT, dpad);
    }

    // The Controls tab's presets (issue #149), each the defaults (RecompFrontend's input_mapping.cpp: Standard) with
    // its changes on top. The controller's set Aiming: Swap Sticks too, which Modern plays with.
    void add_control_presets() {
        using recompinput::GameInput;
        using recompinput::InputDevice;
        using recompinput::InputField;
        auto button = [](SDL_GameControllerButton b) { return InputField::controller_digital(b); };
        auto axis = [](SDL_GameControllerAxis a, bool positive) { return InputField::controller_analog(a, positive); };
        auto key = [](SDL_Scancode k) { return InputField::keyboard(k); };

        recompinput::add_input_preset({ "Standard", InputDevice::Controller, {}, [](int player) {
            conker::look_aim::set_swap_sticks(player, false);
        } });
        // A modern third-person shooter's: LT aims (R), RT fires (Z), the right stick aims while aiming.
        recompinput::add_input_preset({ "Modern", InputDevice::Controller, {
            { GameInput::R, { button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER), axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, true) } },
            { GameInput::Z, { axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, true) } },
        }, [](int player) {
            conker::look_aim::set_swap_sticks(player, true);
        } });
        // The defaults before issue #149: the face buttons where an N64 controller has them (B on X, the C-buttons on
        // Y, B, RB and the right stick's click), R on RT and Z on LT.
        recompinput::add_input_preset({ "Old Skool", InputDevice::Controller, {
            { GameInput::B, { button(recompinput::SDL_CONTROLLER_BUTTON_WEST) } },
            { GameInput::R, { axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, true) } },
            { GameInput::Z, { axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, true) } },
            { GameInput::C_LEFT, { axis(SDL_CONTROLLER_AXIS_RIGHTX, false), button(recompinput::SDL_CONTROLLER_BUTTON_NORTH) } },
            { GameInput::C_RIGHT, { axis(SDL_CONTROLLER_AXIS_RIGHTX, true), button(recompinput::SDL_CONTROLLER_BUTTON_EAST) } },
            { GameInput::C_UP, { axis(SDL_CONTROLLER_AXIS_RIGHTY, false), button(SDL_CONTROLLER_BUTTON_RIGHTSTICK) } },
            { GameInput::C_DOWN, { axis(SDL_CONTROLLER_AXIS_RIGHTY, true), button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) } },
            { GameInput::BACK_MENU, { button(recompinput::SDL_CONTROLLER_BUTTON_WEST) } },
        }, [](int player) {
            conker::look_aim::set_swap_sticks(player, false);
        } });

        // With Z and R on the mouse buttons, the mouse turns the camera too (the C-buttons stay on IJKL).
        recompinput::add_input_preset({ "Standard", InputDevice::Keyboard, {}, [](int) {
            conker::look_aim::turn_on_mouse_camera();
        } });
        // The keyboard's defaults before issue #149.
        recompinput::add_input_preset({ "Classic", InputDevice::Keyboard, {
            { GameInput::B, { key(SDL_SCANCODE_LSHIFT) } },
            { GameInput::L, { key(SDL_SCANCODE_E) } },
            { GameInput::R, { key(SDL_SCANCODE_R) } },
            { GameInput::Z, { key(SDL_SCANCODE_Q) } },
            { GameInput::START, { key(SDL_SCANCODE_RETURN) } },
            { GameInput::C_LEFT, { key(SDL_SCANCODE_LEFT) } },
            { GameInput::C_RIGHT, { key(SDL_SCANCODE_RIGHT) } },
            { GameInput::C_UP, { key(SDL_SCANCODE_UP) } },
            { GameInput::C_DOWN, { key(SDL_SCANCODE_DOWN) } },
            { GameInput::DPAD_LEFT, { key(SDL_SCANCODE_J) } },
            { GameInput::DPAD_RIGHT, { key(SDL_SCANCODE_L) } },
            { GameInput::DPAD_UP, { key(SDL_SCANCODE_I), InputField::mouse(InputField::mouse_wheel_up) } },
            { GameInput::DPAD_DOWN, { key(SDL_SCANCODE_K), InputField::mouse(InputField::mouse_wheel_down) } },
            // B is on Left Shift here, Walk's default (issue #208).
            { GameInput::WALK, { key(SDL_SCANCODE_LCTRL) } },
        }, nullptr });
    }
}

void conker::init_config() {
    std::filesystem::path app_folder = recompui::file::get_app_folder_path();
    if (!app_folder.empty()) {
        std::filesystem::create_directories(app_folder);
    }

    carry_over_moved_settings();

    // The General tab's rumble strength and gyro and mouse sensitivities are added by rumble.cpp and
    // look_aim.cpp instead, with the same ids, so each sits with the settings it goes with: rumble on
    // General, the camera and the stick's aiming on Camera, the mouse and gyro on Mouse & Gyro (each its
    // own tab now that there are so many). Mouse sensitivity defaults to 0, which leaves the mouse, and
    // the cursor, alone. (Each Config is used as soon as it's made: create_config_tab keeps them in a
    // vector, so the next tab can move the last one.)
    recompui::config::GeneralTabOptions general_options{};
    general_options.has_rumble_strength = false;
    general_options.has_gyro_sensitivity = false;
    general_options.has_mouse_sensitivity = false;
    recomp::config::Config& general_config = recompui::config::create_general_tab(general_options);
    conker::rumble::add_options(general_config);
    conker::more_bots::add_options(general_config);
    conker::notices::add_options(general_config);
    conker::local_achievements::add_options(general_config);
    conker::save_states::add_options(general_config);
    conker::cheat_codes::add_options(general_config);
    conker::texture_packs::add_notification_options(general_config);
#if defined(CONKER_NETPLAY)
    conker::netplay_status::add_options(general_config);
#endif
    {
        static const std::vector<recomp::config::ConfigOptionEnumOption> choices = {
            {StartDirectly::Off, "Off", "Off"},
            {StartDirectly::On, "On", "On"},
        };
        general_config.add_enum_option(start_directly_option, "Start Game Directly",
            "Starts the game as soon as the program opens, without the launcher, once a ROM has been picked. Takes "
            "effect the next time it's opened. To get to the launcher while playing (to install mods or turn them on or "
            "off), choose <b>Return to Launcher</b> in the Quit prompt (the settings' top right): the program restarts "
            "at the launcher.",
            choices, StartDirectly::Off);
    }
    {
        static const std::vector<recomp::config::ConfigOptionEnumOption> choices = {
            {WalkSpeed::Quarter, "Quarter", "25%"},
            {WalkSpeed::Half, "Half", "50%"},
            {WalkSpeed::ThreeQuarters, "ThreeQuarters", "75%"},
        };
        general_config.add_enum_option(walk_speed_option, "Walk Speed",
            "While the <recomp-color primary>Walk</recomp-color> key is held (the Controls tab's Hotkeys; Left Shift "
            "by default), the keys bound to the stick push it this far instead of all the way, so Conker walks, or "
            "aims, in small steps. A controller's stick already does this by how far it's pushed.",
            choices, WalkSpeed::Half);
        walk_speed_added = true;
    }
#if defined(_WIN32)
    conker::console_window::add_options(general_config);
#endif
#if defined(CONKER_NETPLAY)
    // Netplay next to General, where it's always in sight: with every tab, the last ones are past the bar's
    // edge, and during a match this is where a player leaves, or the host kicks or moves people.
    conker::netplay_menu::add_tab();
#endif
    conker::look_aim::add_camera_options(recompui::config::create_config_tab("Camera", camera_tab_id, false));
    conker::look_aim::add_mouse_gyro_options(recompui::config::create_config_tab("Mouse & Gyro", mouse_gyro_tab_id, false));

    recomp::config::Config& graphics_config = recompui::config::create_graphics_tab();
    add_graphics_options(graphics_config);
    conker::texture_packs::add_options(graphics_config);

    set_control_descriptions();
    add_control_presets();
    conker::look_aim::add_player_toggles();
    recompui::config::create_controls_tab();

    conker::sound_volumes::add_options(recompui::config::create_sound_tab());

    conker::local_achievements::add_tab();

    recompui::config::create_mods_tab();

    recompui::config::finalize();
}

bool conker::graphics_config_ready() {
    // Not with --headless, which makes no menus: the game still asks for these every frame, and
    // reading them threw ("Graphics config has not been created yet").
    static bool ready = false;
    if (!ready) {
        try {
            (void)recompui::config::get_graphics_config();
            ready = true;
        }
        catch (const std::exception&) {
        }
    }
    return ready;
}

float conker::walk_speed() {
    recomp::config::Config* config = walk_speed_added ? recompui::config::find_option_config(walk_speed_option) : nullptr;
    if (config == nullptr) {
        return 0.5f;
    }
    switch (static_cast<WalkSpeed>(std::get<uint32_t>(config->get_option_value(walk_speed_option)))) {
        case WalkSpeed::Quarter: return 0.25f;
        case WalkSpeed::ThreeQuarters: return 0.75f;
        default: return 0.5f;
    }
}

bool conker::cutscene_aspect::in_4x3() {
    // The netplay settings profile: Expand, the default (the bars are drawn from game memory).
    if (!conker::graphics_config_ready() || conker::netplay_profile::active()) {
        return false;
    }
    const auto value = recompui::config::get_graphics_config().get_option_value(cutscene_aspect_id);
    return static_cast<CutsceneAspect>(std::get<uint32_t>(value)) == CutsceneAspect::Original;
}

bool conker::overscan_borders::hidden() {
    if (!conker::graphics_config_ready()) {
        return true;
    }
    const auto value = recompui::config::get_graphics_config().get_option_value(overscan_borders_id);
    return static_cast<OverscanBorders>(std::get<uint32_t>(value)) == OverscanBorders::Hidden;
}

bool conker::model_detail::always_highest() {
    // The netplay settings profile: Always Highest, the default.
    if (!conker::graphics_config_ready() || conker::netplay_profile::active()) {
        return true;
    }
    const auto value = recompui::config::get_graphics_config().get_option_value(conker_detail_id);
    return static_cast<ConkerDetail>(std::get<uint32_t>(value)) == ConkerDetail::AlwaysHighest;
}

bool conker::fps_counter::enabled() {
    if (!conker::graphics_config_ready()) {
        return false;
    }
    const auto value = recompui::config::get_graphics_config().get_option_value(show_fps_id);
    return static_cast<ShowFps>(std::get<uint32_t>(value)) == ShowFps::On;
}

bool conker::start_game_directly() {
    std::ifstream file(recomp::get_config_path() / (recompui::config::general::id + ".json"));
    if (!file) {
        return false;
    }
    const nlohmann::json json = nlohmann::json::parse(file, nullptr, false);
    if (!json.is_object() || !json.contains(start_directly_option) || !json[start_directly_option].is_string()) {
        return false;
    }
    // Enum values are kept by their keys, as the config reads them (any case).
    std::string value = json[start_directly_option].get<std::string>();
    for (char& c : value) {
        c = (char)std::tolower((unsigned char)c);
    }
    return value == "on";
}
