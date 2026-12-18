#include "playerroster.hpp"

#include <components/misc/utf8stream.hpp>

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

namespace Network
{
    bool validCharacterName(std::string_view name)
    {
        if (name.empty() || name.size() > maxCharacterNameBytes || name.front() == ' ' || name.back() == ' ')
            return false;

        Utf8Stream stream(name);
        while (!stream.eof())
        {
            const auto start = stream.current();
            const auto ch = stream.consume();
            if (ch < 32 || (ch >= 127 && ch <= 159) || (ch >= 0xd800 && ch <= 0xdfff) || ch > 0x10ffff)
                return false;
            // Utf8Stream also decodes overlong sequences. Require the canonical encoding.
            const auto width = ch < 0x80 ? 1 : ch < 0x800 ? 2 : ch < 0x10000 ? 3 : 4;
            if (stream.current() - start != width)
                return false;
        }
        return true;
    }

    PlayerRoster::PlayerRoster(WorldIdentity identity)
        : mIdentity(std::move(identity))
    {
        std::set<CharacterId> characters;
        for (const auto& [account, roster] : mIdentity.mCharacters)
        {
            if (roster.empty() || roster.size() > maxCharacters)
                throw std::invalid_argument("Invalid multiplayer character count");

            std::set<std::string> names;
            for (const auto& character : roster)
            {
                if (!characters.insert(character.mId).second || !validCharacterName(character.mName)
                    || !names.insert(character.mName).second)
                    throw std::invalid_argument("Invalid multiplayer character roster");
            }
        }
        for (const auto& [id, position] : mIdentity.mPositions)
            if (!characters.contains(id) || position.mX < -positionLimit || position.mX > positionLimit
                || position.mY < -positionLimit || position.mY > positionLimit || position.mZ < -positionLimit
                || position.mZ > positionLimit)
                throw std::invalid_argument("Invalid multiplayer character position");
    }

    const CharacterList& PlayerRoster::characters(AccountId account) const
    {
        static const CharacterList empty;
        const auto it = mIdentity.mCharacters.find(account);
        return it == mIdentity.mCharacters.end() ? empty : it->second;
    }

    bool PlayerRoster::hasPlayer(AccountId account) const
    {
        return std::ranges::any_of(mPlayers, [&](const auto& entry) { return entry.second.mAccount == account; });
    }

    bool PlayerRoster::canAdmit(AccountId account, CharacterId id) const
    {
        if (hasPlayer(account))
            return false;
        for (const auto& [owner, roster] : mIdentity.mCharacters)
            if (std::ranges::find(roster, id, &Character::mId) != roster.end())
                return owner == account;
        return characters(account).size() < maxCharacters;
    }

    const ActivePlayer* PlayerRoster::createCharacter(AccountId account, std::string_view name,
        std::optional<CharacterId> portable)
    {
        const auto& existing = characters(account);
        if (hasPlayer(account) || existing.size() >= maxCharacters || !validCharacterName(name)
            || std::ranges::find(existing, name, &Character::mName) != existing.end())
            return nullptr;

        const auto id = portable.value_or(CharacterId::generate());
        if (portable && (!canAdmit(account, id) || mIdentity.mPositions.contains(id)))
            return nullptr;
        auto& roster = mIdentity.mCharacters[account];
        roster.insert(roster.begin(), Character{ id, std::string(name) });
        return spawn(account, id);
    }

    const ActivePlayer* PlayerRoster::selectCharacter(AccountId account, CharacterId character)
    {
        const auto it = mIdentity.mCharacters.find(account);
        if (it == mIdentity.mCharacters.end() || hasPlayer(account))
            return nullptr;

        auto& roster = it->second;
        const auto selected = std::ranges::find(roster, character, &Character::mId);
        if (selected == roster.end())
            return nullptr;

        std::rotate(roster.begin(), selected, selected + 1);
        return spawn(account, character);
    }

    const ActivePlayer* PlayerRoster::spawn(AccountId account, CharacterId character)
    {
        if (mNextActor == 0)
            throw std::runtime_error("Session actor IDs exhausted");

        const auto id = mNextActor++;
        auto& position = mIdentity.mPositions.try_emplace(character, mSpawn).first->second;
        if (std::ranges::any_of(mPlayers, [&](const auto& entry) {
                const auto& other = entry.second.mActor;
                return mIdentity.mPositions.at(entry.second.mCharacter).mCell == position.mCell
                    && other.mX == position.mX && other.mY == position.mY && other.mZ == position.mZ;
            }))
            position = mSpawn;
        const ActivePlayer player{ account, character, ActorState{ id, position.mX, position.mY, 0, position.mZ } };
        return &mPlayers.emplace(id, player).first->second;
    }

    void PlayerRoster::removePlayer(ActorId id)
    {
        mPlayers.erase(id);
    }
}
