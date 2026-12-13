#include "mainmenu.hpp"

#include <MyGUI_Button.h>
#include <MyGUI_InputManager.h>

#include <components/esm/refid.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>
#include <components/widgets/imagebutton.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/luamanager.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "confirmationdialog.hpp"

namespace MWGui
{
    MainMenu::MainMenu(int w, int h)
        : WindowBase("openmw_mainmenu.layout")
        , mWidth(w)
        , mHeight(h)
        , mButtonBox(nullptr)
    {
        mDisableGamepadCursor = Settings::gui().mControllerMenus;
    }

    void MainMenu::onResChange(int w, int h)
    {
        mWidth = w;
        mHeight = h;
        if (isVisible())
            updateMenu();
    }

    void MainMenu::setVisible(bool visible)
    {
        const auto state = MWBase::Environment::get().getStateManager()->getState();
        visible = visible && state != MWBase::StateManager::State_NoGame;
        if (visible)
        {
            updateMenu();
            MWBase::Environment::get().getWindowManager()->setKeyFocusWidget(
                mButtons[state == MWBase::StateManager::State_Running ? "return" : "newgame"]);
        }
        Layout::setVisible(visible);
    }

    void MainMenu::setMenuOverlayOpen(bool open)
    {
        if (mButtonBox)
            mButtonBox->setVisible(!open);
    }

    void MainMenu::onNewGameConfirmed()
    {
        MWBase::Environment::get().getWindowManager()->removeGuiMode(MWGui::GM_MainMenu);
        MWBase::Environment::get().getStateManager()->newGame();
    }

    void MainMenu::onExitConfirmed()
    {
        MWBase::Environment::get().getStateManager()->requestQuit();
    }

    void MainMenu::onButtonClicked(MyGUI::Widget* sender)
    {
        MWBase::WindowManager* winMgr = MWBase::Environment::get().getWindowManager();
        if (winMgr->isMenuOverlayOpen())
            return;

        const std::string& name = *sender->getUserData<std::string>();
        winMgr->playSound(ESM::RefId::stringRefId("Menu Click"));
        if (name == "return")
            winMgr->removeGuiMode(GM_MainMenu);
        else if (name == "exitgame")
        {
            ConfirmationDialog* dialog = winMgr->getConfirmationDialog();
            dialog->askForConfirmation("#{OMWEngine:QuitGameConfirmation}");
            dialog->eventOkClicked.clear();
            dialog->eventOkClicked += MyGUI::newDelegate(this, &MainMenu::onExitConfirmed);
            dialog->eventCancelClicked.clear();
        }
        else if (name == "newgame")
        {
            ConfirmationDialog* dialog = winMgr->getConfirmationDialog();
            dialog->askForConfirmation("#{OMWEngine:NewGameConfirmation}");
            dialog->eventOkClicked.clear();
            dialog->eventOkClicked += MyGUI::newDelegate(this, &MainMenu::onNewGameConfirmed);
            dialog->eventCancelClicked.clear();
        }
        else if (name == "loadgame")
            MWBase::Environment::get().getLuaManager()->requestLoadMenu();
        else if (name == "savegame")
            MWBase::Environment::get().getLuaManager()->requestSaveMenu();
        else if (name == "options")
            MWBase::Environment::get().getLuaManager()->requestOptions();
    }

    bool MainMenu::onControllerButtonEvent(const SDL_ControllerButtonEvent& arg)
    {
        if (arg.button == SDL_CONTROLLER_BUTTON_A)
        {
            MWBase::Environment::get().getWindowManager()->injectKeyPress(MyGUI::KeyCode::Space, 0, false);
        }
        else if (arg.button == SDL_CONTROLLER_BUTTON_B || arg.button == SDL_CONTROLLER_BUTTON_START)
        {
            if (isVisible() && mButtons["return"]->getVisible())
                onButtonClicked(mButtons["return"]);
            else
                MWBase::Environment::get().getWindowManager()->injectKeyPress(MyGUI::KeyCode::Escape, 0, false);
        }
        else if (arg.button == SDL_CONTROLLER_BUTTON_DPAD_UP)
        {
            MyGUI::InputManager::getInstance().injectKeyPress(MyGUI::KeyCode::LeftShift);
            MWBase::Environment::get().getWindowManager()->injectKeyPress(MyGUI::KeyCode::Tab, 0, false);
            MyGUI::InputManager::getInstance().injectKeyRelease(MyGUI::KeyCode::LeftShift);
        }
        else if (arg.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
        {
            MWBase::Environment::get().getWindowManager()->injectKeyPress(MyGUI::KeyCode::Tab, 0, false);
        }
        return true;
    }

    bool MainMenu::exit()
    {
        if (MWBase::Environment::get().getWindowManager()->isMenuOverlayOpen())
            return false;

        return MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_Running;
    }

    void MainMenu::updateMenu()
    {
        setCoord(0, 0, mWidth, mHeight);

        if (!mButtonBox)
            mButtonBox
                = mMainWidget->createWidget<MyGUI::Widget>({}, MyGUI::IntCoord(0, 0, 0, 0), MyGUI::Align::Default);

        int curH = 0;

        MWBase::StateManager::State state = MWBase::Environment::get().getStateManager()->getState();

        std::vector<std::string> buttons;

        if (state == MWBase::StateManager::State_Running)
            buttons.emplace_back("return");

        buttons.emplace_back("newgame");

        if (MWBase::Environment::get().getStateManager()->canSave())
            buttons.emplace_back("savegame");

        if (MWBase::Environment::get().getStateManager()->characterBegin()
            != MWBase::Environment::get().getStateManager()->characterEnd())
            buttons.emplace_back("loadgame");

        buttons.emplace_back("options");

        buttons.emplace_back("exitgame");

        constexpr std::pair<std::string_view, std::string_view> menuLabels[] = {
            { "return", "#{LuaV2Title:ReturnGame}" },
            { "newgame", "#{LuaV2Title:NewGame}" },
            { "savegame", "#{LuaV2Title:SaveGame}" },
            { "loadgame", "#{LuaV2Title:LoadGame}" },
            { "options", "#{LuaV2Title:Options}" },
            { "exitgame", "#{LuaV2Title:Exit}" },
        };
        const auto* vfs = MWBase::Environment::get().getResourceSystem()->getVFS();
        const MyGUI::IntSize textButtonSize{ 160, 40 };
        for (const auto& [id, caption] : menuLabels)
        {
            if (mButtons.find(id) == mButtons.end())
            {
                const std::string prefix = "textures/menu_" + std::string(id);
                const std::string texture = prefix + ".dds";
                MyGUI::Widget* button;
                if (vfs->exists(VFS::Path::Normalized(texture)))
                {
                    auto* image = mButtonBox->createWidget<Gui::ImageButton>("ImageBox", {}, MyGUI::Align::Default);
                    image->setProperty("ImageHighlighted", prefix + "_over.dds");
                    image->setProperty("ImageNormal", texture);
                    image->setProperty("ImagePushed", prefix + "_pressed.dds");
                    button = image;
                }
                else
                {
                    auto* text = mButtonBox->createWidget<MyGUI::Button>("SandTextButtonC", {}, MyGUI::Align::Default);
                    text->setCaptionWithReplacing(caption);
                    button = text;
                }
                const std::string& buttonId = mButtons.emplace(id, button).first->first;
                button->eventMouseButtonClick += MyGUI::newDelegate(this, &MainMenu::onButtonClicked);
                button->setUserData(buttonId);
            }
        }

        // Start by hiding all buttons
        int maxwidth = 0;
        for (const auto& buttonPair : mButtons)
        {
            buttonPair.second->setVisible(false);
            auto* image = buttonPair.second->castType<Gui::ImageButton>(false);
            const auto requested = image ? image->getRequestedSize() : textButtonSize;
            if (requested.width > maxwidth)
                maxwidth = requested.width;
        }

        // Now show and position the ones we want
        for (const std::string& buttonId : buttons)
        {
            auto it = mButtons.find(buttonId);
            assert(it != mButtons.end());
            auto* button = it->second;
            button->setVisible(true);
            auto* image = button->castType<Gui::ImageButton>(false);
            if (!image)
            {
                button->setCoord(
                    (maxwidth - textButtonSize.width) / 2, curH, textButtonSize.width, textButtonSize.height);
                curH += textButtonSize.height;
                continue;
            }

            // By default, assume that all menu buttons textures should have 64 height.
            // If they have a different resolution, scale them.
            MyGUI::IntSize requested = image->getRequestedSize();
            float scale = std::max(1, requested.height) / 64.f;

            image->setImageCoord(MyGUI::IntCoord(0, 0, requested.width, requested.height));
            // Trim off some of the excessive padding
            // TODO: perhaps do this within ImageButton?
            int height = requested.height;
            image->setImageTile(MyGUI::IntSize(requested.width, static_cast<int>(requested.height - 16 * scale)));
            button->setCoord(static_cast<int>((maxwidth - requested.width / scale) / 2), curH,
                static_cast<int>(requested.width / scale), static_cast<int>(height / scale - 16));
            curH += static_cast<int>(height / scale - 16);
        }

        mButtonBox->setCoord(mWidth / 2 - maxwidth / 2, mHeight / 2 - curH / 2, maxwidth, curH);
    }
}
