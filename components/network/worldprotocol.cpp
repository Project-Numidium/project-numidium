#include "worldpacket.hpp"

namespace Network
{
    using namespace Packet;
    using namespace LuaV2;

    std::vector<std::uint8_t> makeCellRegion(const std::set<std::string>& cells)
    {
        Writer out(MessageType::CellRegion);
        for (const auto& cell : cells)
            out.text(cell);
        return std::move(out.mBytes);
    }

    std::optional<std::set<std::string>> readCellRegion(std::span<const std::uint8_t> packet)
    {
        if (!isPacket(packet, MessageType::CellRegion, packet.size()) || packet.size() == headerSize)
            return {};
        try
        {
            Reader in{ packet.subspan(headerSize) };
            std::set<std::string> cells;
            while (!in.mBytes.empty())
            {
                auto id = in.text();
                if (!id.starts_with("cell:") || id.size() == 5 || !cells.insert(std::move(id)).second)
                    return {};
            }
            return cells;
        }
        catch (const InvalidPacket&)
        {
            return {};
        }
    }

    std::vector<std::uint8_t> makeActivated(const ActivationEvent& event)
    {
        Writer out(MessageType::Activated);
        out.text(event.mTarget);
        out.text(event.mActor);
        out.text(event.mAction);
        out.point(event.mPosition);
        return std::move(out.mBytes);
    }

    bool receiveActivated(std::span<const std::uint8_t> packet, World& world)
    {
        if (!isPacket(packet, MessageType::Activated, packet.size()))
            return false;
        try
        {
            Reader in{ packet.subspan(headerSize) };
            const auto target = world.find(in.text());
            auto actor = in.text();
            auto action = in.text();
            const auto position = in.point();
            if (!target || action.empty() || !in.mBytes.empty())
                return false;
            world.activated(target->mState, std::move(actor), std::move(action), position);
            return true;
        }
        catch (const InvalidPacket&)
        {
            return false;
        }
    }

    namespace
    {
        void writeRecovery(Writer& out, const Physics::RecoveryState& state)
        {
            out.integer(static_cast<std::uint8_t>(state.mAttempts));
            if (state.mAttempts)
                out.point(state.mLastPosition);
        }

        Physics::RecoveryState readRecovery(Reader& in)
        {
            Physics::RecoveryState result;
            result.mAttempts = in.integer<std::uint8_t>();
            if (result.mAttempts > Physics::RecoveryState::maxAttempts)
                throw InvalidPacket{};
            if (result.mAttempts)
                result.mLastPosition = in.point();
            return result;
        }
    }

    std::vector<std::uint8_t> makeObjectUpdate(const ObjectState& state, bool removed, std::string_view viewer,
        bool suppressed, double motionTime)
    {
        Writer out(removed ? MessageType::ObjectRemoved : MessageType::ObjectUpdate);
        // Other clients get a session-local character reference, never the persistent roster key.
        if (state.mKind == Kind::Character && state.mId != viewer)
            out.text("character:" + state.mParent);
        else
            out.text(state.mId);
        if (removed)
        {
            // Suppress a native placement without sending any state beyond its content ID.
            if (suppressed)
                out.integer(state.mNetworkId);
            return std::move(out.mBytes);
        }
        out.integer(static_cast<std::uint8_t>(state.mKind));
        out.text(state.mName);
        out.text(state.mParent);
        out.text(state.mRecord);
        out.text(state.mModel);
        if (state.mKind == Kind::Player && state.mCharacter != viewer)
            out.text("character:" + state.mId);
        else
            out.text(state.mCharacter);
        out.text(state.mActor);
        if (state.mKind == Kind::Player)
        {
            const bool speaking = state.mCharacter == viewer && state.mSpeech.has_value();
            out.integer(static_cast<std::uint8_t>(speaking));
            if (speaking)
            {
                const auto& line = *state.mSpeech;
                out.integer(line.mRevision);
                out.text(line.mSpeaker);
                out.text(line.mFile);
                out.text(line.mText);
            }
            const bool visible = state.mCharacter == viewer && state.mInteraction.has_value();
            out.integer(static_cast<std::uint8_t>(visible));
            if (visible)
            {
                const auto& page = *state.mInteraction;
                out.text(page.mTarget);
                out.text(page.mSpeaker);
                out.integer(page.mRevision);
                out.text(page.mText);
                out.integer(static_cast<std::uint8_t>(page.mOptions.size()));
                for (const auto& option : page.mOptions)
                    out.text(option);
                if (page.mData.size() > 96)
                    throw std::length_error("Too many interaction fields");
                out.integer(static_cast<std::uint8_t>(page.mData.size()));
                for (const auto& [key, value] : page.mData)
                {
                    out.text(key);
                    out.attribute(value);
                }
                if (page.mItems.size() > LuaV2::Interaction::MaxItems)
                    throw std::length_error("Too many interaction items");
                out.integer(static_cast<std::uint16_t>(page.mItems.size()));
                for (const auto& [id, item] : page.mItems)
                {
                    out.text(id);
                    out.integer(std::bit_cast<std::uint32_t>(item.mValue));
                }
            }
        }
        out.point(state.mPosition);
        out.point(state.mRotation);
        out.integer(static_cast<std::uint8_t>(state.mOpen));
        out.integer(state.mRevision);
        out.integer(state.mNetworkId);
        if (state.mRigidBodies.size() > 256)
            throw std::length_error("Too many rigid parts");
        out.integer(static_cast<std::uint16_t>(state.mRigidBodies.size()));
        for (const auto& part : state.mRigidBodies)
        {
            out.integer(part.mNode);
            out.point(part.mPose.mPosition);
            for (const float value : part.mPose.mRotation)
                out.integer(std::bit_cast<std::uint32_t>(value));
        }
        out.integer(static_cast<std::uint8_t>(state.mMotion.has_value()));
        if (state.mMotion)
        {
            // Rebase to the snapshot so a late joiner needs no synchronized wall clock.
            const auto& motion = *state.mMotion;
            out.point({ motion.sample(motionTime), motion.mTo, motion.mSecondsPerUnit });
            out.integer(static_cast<std::uint8_t>(motion.mPaused));
        }
        if (state.mKind == LuaV2::Kind::Actor)
        {
            out.integer(state.mTravelSequence);
            out.point(state.mInertia);
            writeRecovery(out, state.mRecovery);
        }
        if (isA(state.mKind, "Actor"))
        {
            out.integer(static_cast<std::uint8_t>(state.mGrounded));
            out.integer(std::bit_cast<std::uint32_t>(state.mBounds.mRadius));
            out.integer(std::bit_cast<std::uint32_t>(state.mBounds.mHeight));
            out.integer(std::bit_cast<std::uint32_t>(state.mBounds.mHalfDepth));
            out.integer(static_cast<std::uint8_t>(state.mMorrowind.has_value()));
            if (state.mMorrowind)
            {
                const auto& actor = *state.mMorrowind;
                out.text(actor.mFaction);
                out.text(actor.mClass);
                out.text(actor.mRace);
                out.integer(std::bit_cast<std::uint32_t>(actor.mFactionRank));
                out.integer(std::bit_cast<std::uint32_t>(actor.mBaseDisposition));
                out.integer(actor.mServices);
                out.integer(static_cast<std::uint8_t>(actor.mOffersTravel));
                out.integer(static_cast<std::uint8_t>(actor.mStats != nullptr));
                if (actor.mStats)
                {
                    out.integer(static_cast<std::uint8_t>(actor.mStats->size()));
                    for (const auto& [name, stat] : *actor.mStats)
                    {
                        out.text(name);
                        out.integer(std::bit_cast<std::uint64_t>(stat.mBase));
                        out.integer(std::bit_cast<std::uint64_t>(stat.mProgress));
                    }
                }
            }
        }
        if (state.mKind == Kind::Inventory)
        {
            out.integer(std::bit_cast<std::uint32_t>(state.mCapacity));
            out.integer(std::bit_cast<std::uint32_t>(state.mEncumbrance));
            out.integer(static_cast<std::uint8_t>(state.mResolved));
        }
        if (state.mKind == Kind::Equipment)
        {
            out.integer(static_cast<std::uint8_t>(state.mSlots.size()));
            for (const auto& [slot, record] : state.mSlots)
            {
                out.text(slot);
                out.text(record);
            }
        }
        if (isA(state.mKind, "Item"))
        {
            const auto& item = state.mStack.value();
            out.integer(item.mCount);
            out.integer(std::bit_cast<std::uint32_t>(item.mWeight));
            out.integer(std::bit_cast<std::uint32_t>(item.mLegacy.mCondition));
            out.integer(std::bit_cast<std::uint32_t>(item.mLegacy.mCharge));
            out.text(item.mLegacy.mSoul);
            out.text(item.mLegacy.mOwner);
            out.text(item.mLegacy.mFaction);
            out.text(item.mLegacy.mScript);
            out.text(item.mSlot);
            out.integer(std::bit_cast<std::uint32_t>(item.mLegacy.mType));
        }
        out.integer(static_cast<std::uint8_t>(state.mAttributes.size()));
        for (const auto& [key, value] : state.mAttributes)
        {
            out.text(key);
            out.attribute(value);
        }
        out.integer(static_cast<std::uint8_t>(state.mViewerData.size()));
        for (const auto& [group, fields] : state.mViewerData)
        {
            out.text(group);
            out.integer(static_cast<std::uint32_t>(fields.size()));
            for (const auto& [key, value] : fields)
            {
                out.text(key);
                out.attribute(value);
            }
        }
        if (state.mKind == Kind::Record)
        {
            const auto& data = state.mRecordData;
            out.text(data ? data->mCollection : "");
            if (data)
            {
                out.integer(std::uint8_t(data->mGenerated));
                out.integer(std::uint8_t(data->mMutable));
                out.integer(std::uint8_t(data->mEffects.size()));
                for (const auto& effect : data->mEffects)
                {
                    out.integer(std::uint8_t(effect.size()));
                    for (const auto& [key, value] : effect)
                    {
                        out.text(key);
                        out.attribute(value);
                    }
                }
            }
        }
        return std::move(out.mBytes);
    }

    std::vector<std::uint8_t> makeRemoteEvent(const RemoteMessage& event)
    {
        Writer out(MessageType::RemoteEvent);
        out.text(event.mName);
        out.integer(static_cast<std::uint8_t>(event.mArguments.size()));
        for (const auto& arg : event.mArguments)
        {
            const auto* reference = std::get_if<EventObject>(&arg);
            out.integer(static_cast<std::uint8_t>(reference != nullptr));
            if (reference)
                out.text(reference->mId);
            else if (auto text = std::get_if<std::string>(&arg))
                out.attribute(*text);
            else if (auto number = std::get_if<double>(&arg))
                out.attribute(*number);
            else
                out.attribute(std::get<bool>(arg));
        }
        return std::move(out.mBytes);
    }

    std::optional<RemoteMessage> readRemoteEvent(std::span<const std::uint8_t> packet)
    {
        if (!isPacket(packet, MessageType::RemoteEvent, packet.size()))
            return {};
        try
        {
            Reader in{ packet.subspan(headerSize) };
            RemoteMessage event;
            event.mName = in.text(64);
            const auto count = in.integer<std::uint8_t>();
            if (event.mName.empty() || count > 8)
                return {};
            for (unsigned i = 0; i < count; ++i)
            {
                if (in.flag())
                    event.mArguments.emplace_back(EventObject{ in.text(256) });
                else
                    std::visit([&](const auto& arg) { event.mArguments.emplace_back(arg); }, in.attribute());
            }
            if (in.mBytes.empty())
                return event;
        }
        catch (const InvalidPacket&)
        {
        }
        return {};
    }

    namespace
    {
        enum Field : std::uint8_t
        {
            Position = 1, Rotation = 2, Inertia = 4, Revision = 8, Grounded = 16, Open = 32, AttributeChanges = 64
        };

        ObjectUpdate readDelta(Reader& in, const World& world)
        {
            const auto object = world.find(in.text());
            const auto flags = in.integer<std::uint8_t>();
            if (!object || !flags || flags >= 128)
                throw InvalidPacket{};
            auto state = object->mState;
            if (flags & Position)
                state.mPosition = in.point();
            if (flags & Rotation)
                state.mRotation = in.point();
            if (flags & Inertia)
            {
                state.mInertia = in.point();
                if (std::hypot(state.mInertia.mX, state.mInertia.mY, state.mInertia.mZ) > 4096)
                    throw InvalidPacket{};
            }
            if (flags & Revision)
                state.mRevision = in.integer<std::uint32_t>();
            if (flags & Grounded)
            {
                state.mGrounded = in.flag();
                if (state.mKind == Kind::Actor)
                    state.mRecovery = readRecovery(in);
            }
            if (flags & Open)
                state.mOpen = in.flag();
            if (flags & AttributeChanges)
            {
                const auto count = in.integer<std::uint8_t>();
                if (!count || count > 192)
                    throw InvalidPacket{};
                for (unsigned i = 0; i < count; ++i)
                {
                    const auto key = in.text(64);
                    if (key.empty())
                        throw InvalidPacket{};
                    if (in.flag())
                        state.mAttributes[key] = in.attribute();
                    else
                        state.mAttributes.erase(key);
                }
                if (state.mAttributes.size() > 96)
                    throw InvalidPacket{};
            }
            if (!in.mBytes.empty())
                throw InvalidPacket{};
            return { std::move(state), false };
        }
    }

    // Reliable ordered delivery lets each recipient use their previous filtered state as a baseline.
    std::vector<std::uint8_t> makeObjectDelta(
        const ObjectState& before, const ObjectState& state, std::string_view viewer, double motionTime)
    {
        if (before == state)
            return {};
        if (state.mKind == Kind::Character || before.mId != state.mId || before.mKind != state.mKind
            || before.mRecordData != state.mRecordData || before.mName != state.mName || before.mParent != state.mParent
            || before.mRecord != state.mRecord || before.mModel != state.mModel || before.mCharacter != state.mCharacter
            || before.mActor != state.mActor || before.mNetworkId != state.mNetworkId || before.mBounds != state.mBounds
            || before.mStack != state.mStack || before.mCapacity != state.mCapacity
            || before.mEncumbrance != state.mEncumbrance || before.mResolved != state.mResolved
            || before.mSlots != state.mSlots || before.mMorrowind != state.mMorrowind
            || before.mTravelSequence != state.mTravelSequence || before.mInteraction != state.mInteraction
            || before.mSpeech != state.mSpeech || before.mViewerData != state.mViewerData
            || before.mMotion != state.mMotion || before.mRigidBodies != state.mRigidBodies)
            return makeObjectUpdate(state, false, viewer, false, motionTime);

        Writer out(MessageType::ObjectDelta);
        out.text(state.mId);
        const auto offset = out.mBytes.size();
        out.integer<std::uint8_t>(0);
        std::uint8_t flags = 0;
        const auto point = [&](Field field, Point previous, Point current) {
            if (previous != current)
            {
                flags |= field;
                out.point(current);
            }
        };
        point(Position, before.mPosition, state.mPosition);
        point(Rotation, before.mRotation, state.mRotation);
        point(Inertia, before.mInertia, state.mInertia);
        if (before.mRevision != state.mRevision)
        {
            flags |= Revision;
            out.integer(state.mRevision);
        }
        if (before.mGrounded != state.mGrounded || (state.mKind == Kind::Actor && before.mRecovery != state.mRecovery))
        {
            flags |= Grounded;
            out.integer(static_cast<std::uint8_t>(state.mGrounded));
            if (state.mKind == Kind::Actor)
                writeRecovery(out, state.mRecovery);
        }
        if (before.mOpen != state.mOpen)
        {
            flags |= Open;
            out.integer(static_cast<std::uint8_t>(state.mOpen));
        }
        if (before.mAttributes != state.mAttributes)
        {
            flags |= AttributeChanges;
            const auto count = out.mBytes.size();
            out.integer<std::uint8_t>(0);
            for (const auto& [name, value] : before.mAttributes)
                if (!state.mAttributes.contains(name))
                {
                    ++out.mBytes[count];
                    out.text(name);
                    out.integer<std::uint8_t>(0);
                }
            for (const auto& [name, value] : state.mAttributes)
            {
                const auto old = before.mAttributes.find(name);
                if (old != before.mAttributes.end() && old->second == value)
                    continue;
                ++out.mBytes[count];
                out.text(name);
                out.integer<std::uint8_t>(1);
                out.attribute(value);
            }
        }
        out.mBytes[offset] = flags;
        return std::move(out.mBytes);
    }

    std::optional<ObjectUpdate> readObjectUpdate(std::span<const std::uint8_t> packet, const World* world)
    {
        if (world && isPacket(packet, MessageType::ObjectDelta, packet.size()))
        {
            try
            {
                Reader in{ packet.subspan(headerSize) };
                return readDelta(in, *world);
            }
            catch (const InvalidPacket&)
            {
                return {};
            }
        }
        const bool removed = isPacket(packet, MessageType::ObjectRemoved, packet.size());
        if (!removed && !isPacket(packet, MessageType::ObjectUpdate, packet.size()))
            return {};
        try
        {
            Reader in{ packet.subspan(headerSize) };
            ObjectState state;
            state.mId = in.text();
            if (state.mId.empty())
                return {};
            if (!removed)
            {
                state.mKind = static_cast<Kind>(in.integer<std::uint8_t>());
                if (state.mKind > Kind::Record)
                    return {};
                state.mName = in.text();
                state.mParent = in.text();
                state.mRecord = in.text();
                state.mModel = in.text();
                state.mCharacter = in.text();
                state.mActor = in.text();
                if (state.mKind == Kind::Player && in.flag())
                {
                    auto& line = state.mSpeech.emplace();
                    line.mRevision = in.integer<std::uint32_t>();
                    line.mSpeaker = in.text();
                    line.mFile = in.text(256);
                    line.mText = in.text(2048);
                    if (!line.mRevision || line.mFile.empty())
                        return {};
                }
                if (state.mKind == Kind::Player && in.flag())
                {
                    auto& page = state.mInteraction.emplace();
                    page.mTarget = in.text();
                    page.mSpeaker = in.text();
                    page.mRevision = in.integer<std::uint32_t>();
                    page.mText = in.text();
                    const auto count = in.integer<std::uint8_t>();
                    if (page.mTarget.empty() || !page.mRevision || count > 64)
                        return {};
                    for (unsigned i = 0; i < count; ++i)
                        page.mOptions.push_back(in.text(256));
                    const auto fields = in.integer<std::uint8_t>();
                    if (fields > 96)
                        return {};
                    for (unsigned i = 0; i < fields; ++i)
                    {
                        const auto key = in.text(128);
                        if (key.empty() || !page.mData.emplace(key, in.attribute()).second)
                            return {};
                    }
                    const auto items = in.integer<std::uint16_t>();
                    if (items > LuaV2::Interaction::MaxItems)
                        return {};
                    for (unsigned i = 0; i < items; ++i)
                    {
                        const auto id = in.text(128);
                        const auto value = std::bit_cast<std::int32_t>(in.integer<std::uint32_t>());
                        if (id.empty() || !page.mItems.emplace(id, LuaV2::Interaction::Item{ {}, value }).second)
                            return {};
                    }
                }
                state.mPosition = in.point();
                state.mRotation = in.point();
                state.mOpen = in.flag();
                state.mRevision = in.integer<std::uint32_t>();
                state.mNetworkId = in.integer<std::uint32_t>();
                const auto parts = in.integer<std::uint16_t>();
                if (parts > 256 || (parts && (!state.mNetworkId || state.mId != std::to_string(state.mNetworkId))))
                    return {};
                std::set<std::uint32_t> nodes;
                for (unsigned i = 0; i < parts; ++i)
                {
                    auto& part = state.mRigidBodies.emplace_back();
                    part.mNode = in.integer<std::uint32_t>();
                    part.mPose.mPosition = in.point();
                    float norm = 0;
                    for (float& value : part.mPose.mRotation)
                    {
                        value = std::bit_cast<float>(in.integer<std::uint32_t>());
                        norm += value * value;
                    }
                    if (!(std::abs(norm - 1) < 1e-5f) || !nodes.insert(part.mNode).second)
                        return {};
                }
                if (in.flag())
                {
                    const auto [from, to, seconds] = in.point();
                    if (from < 0 || from > 1 || to < 0 || to > 1 || seconds <= 0)
                        return {};
                    state.mMotion = Physics::KinematicMotion{ from, to, seconds, 0, in.flag() };
                }
                if (state.mKind == LuaV2::Kind::Actor)
                {
                    state.mTravelSequence = in.integer<std::uint32_t>();
                    state.mInertia = in.point();
                    state.mRecovery = readRecovery(in);
                    if (std::hypot(state.mInertia.mX, state.mInertia.mY, state.mInertia.mZ) > 4096)
                        return {};
                }
                if (isA(state.mKind, "Actor"))
                {
                    state.mGrounded = in.flag();
                    auto& [radius, height, depth] = state.mBounds;
                    radius = std::bit_cast<float>(in.integer<std::uint32_t>());
                    height = std::bit_cast<float>(in.integer<std::uint32_t>());
                    depth = std::bit_cast<float>(in.integer<std::uint32_t>());
                    if (!(radius > 0 && radius <= 256 && height > 0 && height <= 1024 && depth > 0 && depth <= radius))
                        throw InvalidPacket{};
                }
                if (isA(state.mKind, "Actor") && in.flag())
                {
                    auto& actor = state.mMorrowind.emplace();
                    actor.mFaction = in.text();
                    actor.mClass = in.text();
                    actor.mRace = in.text();
                    actor.mFactionRank = std::bit_cast<int>(in.integer<std::uint32_t>());
                    actor.mBaseDisposition = std::bit_cast<int>(in.integer<std::uint32_t>());
                    actor.mServices = in.integer<std::uint32_t>();
                    actor.mOffersTravel = in.flag();
                    if (in.flag())
                    {
                        auto stats = std::make_shared<StatSheet>();
                        const auto count = in.integer<std::uint8_t>();
                        for (int i = 0; i < count; ++i)
                        {
                            auto name = in.text(64);
                            const auto base = std::bit_cast<double>(in.integer<std::uint64_t>());
                            const auto progress = std::bit_cast<double>(in.integer<std::uint64_t>());
                            if (name.empty() || !std::isfinite(base) || !std::isfinite(progress)
                                || (progress != -1 && (progress < 0 || progress >= 1))
                                || !stats->emplace(name, StatValue{ base, progress }).second)
                                throw InvalidPacket{};
                        }
                        actor.mStats = std::move(stats);
                    }
                }
                if (state.mKind == Kind::Inventory)
                {
                    state.mCapacity = std::bit_cast<float>(in.integer<std::uint32_t>());
                    state.mEncumbrance = std::bit_cast<float>(in.integer<std::uint32_t>());
                    state.mResolved = in.flag();
                    if (!std::isfinite(state.mCapacity) || !std::isfinite(state.mEncumbrance))
                        return {};
                }
                if (state.mKind == Kind::Equipment)
                {
                    const auto size = in.integer<std::uint8_t>();
                    for (unsigned i = 0; i < size; ++i)
                    {
                        auto slot = in.text(64);
                        if (slot.empty() || !state.mSlots.emplace(slot, in.text()).second)
                            return {};
                    }
                }
                if (isA(state.mKind, "Item"))
                {
                    auto& item = state.mStack.emplace();
                    item.mCount = in.integer<std::uint32_t>();
                    item.mWeight = std::bit_cast<float>(in.integer<std::uint32_t>());
                    item.mLegacy.mCondition = std::bit_cast<int>(in.integer<std::uint32_t>());
                    item.mLegacy.mCharge = std::bit_cast<float>(in.integer<std::uint32_t>());
                    if (!item.mCount || !std::isfinite(item.mWeight) || item.mWeight < 0
                        || !std::isfinite(item.mLegacy.mCharge))
                        return {};
                    item.mLegacy.mSoul = in.text();
                    item.mLegacy.mOwner = in.text();
                    item.mLegacy.mFaction = in.text();
                    item.mLegacy.mScript = in.text();
                    item.mSlot = in.text();
                    item.mLegacy.mType = std::bit_cast<int>(in.integer<std::uint32_t>());
                }
                const auto count = in.integer<std::uint8_t>();
                if (count > 96)
                    return {};
                for (unsigned i = 0; i < count; ++i)
                {
                    const auto key = in.text(64);
                    if (key.empty() || !state.mAttributes.emplace(key, in.attribute()).second)
                        return {};
                }
                const auto groups = in.integer<std::uint8_t>();
                for (unsigned i = 0; i < groups; ++i)
                {
                    const auto name = in.text(64);
                    const auto size = in.integer<std::uint32_t>();
                    if (name.empty() || size > 65536 || state.mViewerData.contains(name))
                        return {};
                    auto& fields = state.mViewerData[name];
                    for (unsigned j = 0; j < size; ++j)
                    {
                        const auto key = in.text(512);
                        if (key.empty() || !fields.emplace(key, in.attribute()).second)
                            return {};
                    }
                }
                if (state.mKind == Kind::Record)
                {
                    const auto group = in.text(48);
                    if (!group.empty())
                    {
                        auto data = std::make_shared<RecordData>();
                        data->mCollection = group;
                        data->mGenerated = in.flag();
                        data->mMutable = in.flag();
                        const auto rows = in.integer<std::uint8_t>();
                        if (rows > 8)
                            return {};
                        for (unsigned row = 0; row < rows; ++row)
                        {
                            auto& effect = data->mEffects.emplace_back();
                            const auto fields = in.integer<std::uint8_t>();
                            if (fields > 8)
                                return {};
                            for (unsigned j = 0; j < fields; ++j)
                            {
                                const auto key = in.text(24);
                                if (key.empty() || !effect.emplace(key, in.attribute()).second)
                                    return {};
                            }
                        }
                        state.mRecordData = std::move(data);
                    }
                }
            }
            const bool suppressed = removed && !in.mBytes.empty();
            if (suppressed)
            {
                state.mNetworkId = in.integer<std::uint32_t>();
                if (!state.mNetworkId || state.mNetworkId >= 0xff000000u || state.mId != std::to_string(state.mNetworkId))
                    return {};
            }
            if (!in.mBytes.empty())
                return {};
            return ObjectUpdate{ std::move(state), removed, suppressed };
        }
        catch (const InvalidPacket&)
        {
            return {};
        }
    }
}
