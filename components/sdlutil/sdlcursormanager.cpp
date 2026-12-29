#include "sdlcursormanager.hpp"

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include <SDL3/SDL_endian.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_render.h>

#include <components/debug/debuglog.hpp>

#include "imagetosurface.hpp"

namespace SDLUtil
{

    SDLCursorManager::SDLCursorManager()
        : mEnabled(false)
        , mInitialized(false)
    {
    }

    SDLCursorManager::~SDLCursorManager()
    {
        CursorMap::const_iterator cursIter = mCursorMap.begin();

        while (cursIter != mCursorMap.end())
        {
            SDL_DestroyCursor(cursIter->second);
            ++cursIter;
        }

        mCursorMap.clear();
    }

    void SDLCursorManager::setEnabled(bool enabled)
    {
        if (mInitialized && enabled == mEnabled)
            return;

        mInitialized = true;
        mEnabled = enabled;

        // turn on hardware cursors
        if (enabled)
        {
            _setGUICursor(mCurrentCursor);
        }
        // turn off hardware cursors
        else
        {
            SDL_HideCursor();
        }
    }

    void SDLCursorManager::cursorChanged(std::string_view name)
    {
        mCurrentCursor = name;
        _setGUICursor(mCurrentCursor);
    }

    void SDLCursorManager::_setGUICursor(std::string_view name)
    {
        auto it = mCursorMap.find(name);
        if (it == mCursorMap.end())
            it = mCursorMap.find("arrow");
        if (it != mCursorMap.end())
            SDL_SetCursor(it->second);
        else if (auto* fallback = SDL_GetDefaultCursor())
            SDL_SetCursor(fallback);
    }

    void SDLCursorManager::createCursor(std::string_view name, double rotDegrees, const Render::Texture& image,
        int hotspotX, int hotspotY, int cursorWidth, int cursorHeight)
    {
#ifndef ANDROID
        _createCursorFromResource(name, rotDegrees, image, hotspotX, hotspotY, cursorWidth, cursorHeight);
#endif
    }

    void SDLCursorManager::removeCursor(std::string_view name)
    {
        auto it = mCursorMap.find(name);
        if (it == mCursorMap.end())
            return;
        SDL_DestroyCursor(it->second);
        mCursorMap.erase(it);
    }

    SDLUtil::SurfaceUniquePtr decompress(
        const Render::Texture& source, double rotDegrees, int cursorWidth, int cursorHeight)
    {
        auto cursorSurfacePtr = imageToSurface(source);
        SDLUtil::SurfaceUniquePtr targetSurface(
            SDL_CreateSurface(cursorWidth, cursorHeight, SDL_PIXELFORMAT_RGBA32),
            SDL_DestroySurface);
        if (!targetSurface)
            throw std::runtime_error(std::string("Failed to create cursor target surface: ") + SDL_GetError());
        std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
            SDL_CreateSoftwareRenderer(targetSurface.get()), SDL_DestroyRenderer);
        if (!renderer)
            throw std::runtime_error(std::string("Failed to create cursor renderer: ") + SDL_GetError());

        if (!SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, 0) || !SDL_RenderClear(renderer.get()))
            throw std::runtime_error(std::string("Failed to clear cursor renderer: ") + SDL_GetError());

        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> cursorTexture(
            SDL_CreateTextureFromSurface(renderer.get(), cursorSurfacePtr.get()), SDL_DestroyTexture);
        if (!cursorTexture)
            throw std::runtime_error(std::string("Failed to create cursor texture: ") + SDL_GetError());

        if (!SDL_SetTextureScaleMode(cursorTexture.get(), SDL_SCALEMODE_LINEAR)
            || !SDL_RenderTextureRotated(renderer.get(), cursorTexture.get(), nullptr, nullptr, -rotDegrees, nullptr, SDL_FLIP_NONE)
            || !SDL_FlushRenderer(renderer.get()))
            throw std::runtime_error(std::string("Failed to render cursor texture: ") + SDL_GetError());

        return targetSurface;
    }

    void SDLCursorManager::_createCursorFromResource(std::string_view name, double rotDegrees,
        const Render::Texture& image, int hotspotX, int hotspotY, int cursorWidth, int cursorHeight)
    {
        try
        {
            auto surface = decompress(image, rotDegrees, cursorWidth, cursorHeight);

            // set the cursor and store it for later
            SDL_Cursor* curs = SDL_CreateColorCursor(surface.get(), hotspotX, hotspotY);
            if (curs == nullptr)
                throw std::runtime_error(std::string("Failed to create cursor: ") + SDL_GetError());

            storeCursor(name, curs);
        }
        catch (std::exception& e)
        {
            Log(Debug::Warning) << e.what();
            Log(Debug::Warning) << "Using default cursor.";
            return;
        }
    }

    void SDLCursorManager::storeCursor(std::string_view name, SDL_Cursor* cursor)
    {
        std::unique_ptr<SDL_Cursor, decltype(&SDL_DestroyCursor)> pending(cursor, SDL_DestroyCursor);
        const auto [it, inserted] = mCursorMap.try_emplace(std::string(name), cursor);
        SDL_Cursor* previous = inserted ? nullptr : std::exchange(it->second, cursor);
        pending.release();

        // Refresh the current cursor if its image or the arrow fallback changed.
        if (mCurrentCursor == name || (name == "arrow" && mCursorMap.find(mCurrentCursor) == mCursorMap.end()))
            _setGUICursor(mCurrentCursor);
        if (previous)
            SDL_DestroyCursor(previous);
    }

}
