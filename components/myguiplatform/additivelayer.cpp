#include "additivelayer.hpp"

#include "myguirendermanager.hpp"

namespace MyGUIPlatform
{

    void AdditiveLayer::renderToTarget(MyGUI::IRenderTarget* target, bool update)
    {
        RenderManager& renderManager = static_cast<RenderManager&>(MyGUI::RenderManager::getInstance());

        renderManager.setAdditive(true);

        MyGUI::OverlappedLayer::renderToTarget(target, update);

        renderManager.setAdditive(false);
    }

}
