#include "worldsession.hpp"

#include <components/misc/utf8stream.hpp>

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace Network
{
    namespace
    {
        constexpr std::int32_t positionLimit = 1000000;
        constexpr std::int32_t straightStep = 32;
        constexpr std::int32_t diagonalStep = 22;

        std::int32_t moveAxis(std::int32_t position, MoveAxis axis, std::int32_t step)
        {
            if (axis == MoveAxis::Negative)
                return std::max(position - step, -positionLimit);
            if (axis == MoveAxis::Positive)
                return std::min(position + step, positionLimit);
            return position;
        }
    }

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

    WorldSession::WorldSession(ContentFingerprint fingerprint, std::uint32_t doorId, WorldIdentity identity,
        std::shared_ptr<const Scripting::Bundle> scripts)
        : WorldSession(fingerprint, DoorState{ doorId }, std::move(identity), std::move(scripts))
    {
    }

    WorldSession::WorldSession(ContentFingerprint fingerprint, DoorState door, WorldIdentity identity,
        std::shared_ptr<const Scripting::Bundle> scripts)
        : mIdentity(std::move(identity))
        , mScripts(std::move(scripts))
        , mFingerprint(fingerprint)
        , mDoor(door)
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
                || position.mY < -positionLimit || position.mY > positionLimit)
                throw std::invalid_argument("Invalid multiplayer character position");
    }

    bool WorldSession::activate(DoorActivation request)
    {
        if (request.mId != mDoor.mId || request.mExpectedRevision != mDoor.mRevision
            || mDoor.mRevision == std::numeric_limits<std::uint32_t>::max())
            return false;
        mDoor.mOpen = !mDoor.mOpen;
        ++mDoor.mRevision;
        return true;
    }

    const CharacterList& WorldSession::characters(AccountId account) const
    {
        static const CharacterList empty;
        const auto it = mIdentity.mCharacters.find(account);
        return it == mIdentity.mCharacters.end() ? empty : it->second;
    }

    bool WorldSession::hasPlayer(AccountId account) const
    {
        return std::ranges::any_of(mPlayers, [&](const auto& entry) { return entry.second.mAccount == account; });
    }

    const ActivePlayer* WorldSession::createCharacter(AccountId account, std::string_view name)
    {
        const auto& existing = characters(account);
        if (hasPlayer(account) || existing.size() >= maxCharacters || !validCharacterName(name)
            || std::ranges::find(existing, name, &Character::mName) != existing.end())
            return nullptr;

        const auto id = CharacterId::generate();
        auto& roster = mIdentity.mCharacters[account];
        roster.insert(roster.begin(), Character{ id, std::string(name) });
        return spawn(account, id);
    }

    const ActivePlayer* WorldSession::selectCharacter(AccountId account, CharacterId character)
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

    const ActivePlayer* WorldSession::spawn(AccountId account, CharacterId character)
    {
        if (mNextActor == 0)
            throw std::runtime_error("Session actor IDs exhausted");

        const auto id = mNextActor++;
        const auto position = mIdentity.mPositions[character];
        const ActivePlayer player{ account, character, ActorState{ id, position.mX, position.mY } };
        return &mPlayers.emplace(id, player).first->second;
    }

    void WorldSession::removePlayer(ActorId id)
    {
        mPlayers.erase(id);
    }

    std::optional<ActorState> WorldSession::movePlayer(ActorId id, MovementIntent intent)
    {
        const auto player = mPlayers.find(id);
        if (player == mPlayers.end())
            return {};
        auto& actor = player->second.mActor;
        if (intent.mSequence <= actor.mMovementSequence)
            return {};
        const auto step
            = intent.mX != MoveAxis::Neutral && intent.mY != MoveAxis::Neutral ? diagonalStep : straightStep;
        actor.mX = moveAxis(actor.mX, intent.mX, step);
        actor.mY = moveAxis(actor.mY, intent.mY, step);
        actor.mMovementSequence = intent.mSequence;
        mIdentity.mPositions.at(player->second.mCharacter) = { actor.mX, actor.mY };
        return actor;
    }
}
