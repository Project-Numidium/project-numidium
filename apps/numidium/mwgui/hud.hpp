#ifndef NUMIDIUM_GAME_MWGUI_HUD_H
#define NUMIDIUM_GAME_MWGUI_HUD_H

#include "windowbase.hpp"

namespace MWGui
{
    class DragAndDrop;

    class HUD : public WindowBase
    {
    public:
        explicit HUD(DragAndDrop* dragAndDrop);
        virtual ~HUD();

        /// Set time left for the player to start drowning
        /// @param time time left to start drowning
        /// @param maxTime how long we can be underwater (in total) until drowning starts
        void setDrowningTimeLeft(float time, float maxTime);
        void setDrowningBarVisible(bool visible);

        void setCrosshairVisible(bool visible);
        void setCrosshairHighlighted(bool highlighted);

        void setMouseEmulationCursorVisible(bool visible);
        void setMouseEmulationCursorPosition(int left, int top);

        void onFrame(float dt) override;

        bool getWorldMouseOver() { return mWorldMouseOver; }

        void dropDraggedItem(float mouseX, float mouseY);

    private:
        MyGUI::ProgressBar* mDrowning = nullptr;
        MyGUI::ImageBox* mCrosshair = nullptr;
        MyGUI::ImageBox* mMouseEmulationCursor = nullptr;
        MyGUI::Widget *mDrowningBar = nullptr, *mDrowningFrame = nullptr, *mDrowningFlash = nullptr;
        DragAndDrop* mDragAndDrop;
        float mDrowningFlashTheta = 0.f;

        bool mWorldMouseOver = false;
        bool mIsDrowning = false;

        void onWorldClicked(MyGUI::Widget* sender);
        void onWorldMouseOver(MyGUI::Widget* sender, int x, int y);
        void onWorldMouseLostFocus(MyGUI::Widget* sender, MyGUI::Widget* newWidget);
    };
}

#endif
