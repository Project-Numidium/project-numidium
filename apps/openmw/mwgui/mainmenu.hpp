#ifndef OPENMW_GAME_MWGUI_MAINMENU_H
#define OPENMW_GAME_MWGUI_MAINMENU_H

#include <map>
#include <string>

#include "windowbase.hpp"

namespace MWGui
{
    class MainMenu : public WindowBase
    {
        int mWidth;
        int mHeight;

    public:
        MainMenu(int w, int h);

        void onResChange(int w, int h) override;
        bool onControllerButtonEvent(const SDL_ControllerButtonEvent& arg) override;

        void setVisible(bool visible) override;
        void setMenuOverlayOpen(bool open);

        bool exit() override;

    private:
        MyGUI::Widget* mButtonBox;

        std::map<std::string, MyGUI::Widget*, std::less<>> mButtons;

        void onButtonClicked(MyGUI::Widget* sender);
        void onNewGameConfirmed();
        void onExitConfirmed();

        void updateMenu();

    };

}

#endif
