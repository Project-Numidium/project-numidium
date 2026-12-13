#ifndef GAME_STATE_CHARACTER_H
#define GAME_STATE_CHARACTER_H

#include <filesystem>
#include <string_view>

#include <components/esm3/savedgame.hpp>

namespace MWState
{
    struct Slot
    {
        std::filesystem::path mPath;
        ESM::SavedGame mProfile;
        std::filesystem::file_time_type mTimeStamp;
    };

    std::string_view getFirstGameFile(const std::vector<std::string>& contentFiles);

    class Character
    {
    public:
        typedef std::vector<Slot>::const_reverse_iterator SlotIterator;

    private:
        std::filesystem::path mPath;
        std::vector<Slot> mSlots;

        void addSlot(const std::filesystem::path& path, const std::string& game);

    public:
        Character(const std::filesystem::path& saves, const std::string& game);

        void cleanup();
        ///< Delete the directory we used, if it is empty

        std::filesystem::path prepareNewSlot(std::string_view description);
        void commitSlot(Slot slot, const Slot* overwritten);

        /// \note Slot must belong to this character.
        ///
        /// \attention The \a slot pointer will be invalidated by this call.
        void deleteSlot(const Slot* slot);

        SlotIterator begin() const;
        ///< Adding, overwriting, or deleting a slot can invalidate the returned iterator.

        SlotIterator end() const;

        const std::filesystem::path& getPath() const;

        const ESM::SavedGame& getSignature() const;
        ///< Return signature information for this character.
        ///
        /// \attention This function must not be called if there are no slots.

        friend bool operator<(const Character& left, const Character& right);
    };

    bool operator<(const Slot& left, const Slot& right);
    bool operator<(const Character& left, const Character& right);
}

#endif
