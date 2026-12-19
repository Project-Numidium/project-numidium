#include <apps/numidium/mwluav2/classes/services/soundservice.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/runtime.hpp>
#include <components/luav2/world.hpp>

#include <iostream>

int main()
{
    using namespace LuaV2;
    try
    {
        auto world = std::make_shared<World>(false);
        world->put({ .mId = "outside", .mKind = Kind::NPC });
        world->put({ .mId = "inside", .mKind = Kind::NPC });
        ObjectState player{ .mId = "player", .mKind = Kind::Player };
        player.mSpeech = Speech{ 1, "outside", "outside.wav", "Outside" };
        world->put(player);

        auto bundle = std::make_shared<Bundle>();
        bundle->mSources.push_back({ ScriptKind::Client, "voice.v2.lua", R"(
            local services = Numidium.Services
            local sound = services.Test.SoundService
            local interaction = services.InteractionService
            local line = interaction:GetSpeech()
            assert(line.Speaker.IsValid)
            services.PlayerService.LocalPlayer:GetPropertyChangedSignal('Speech'):Connect(function()
                line = interaction:GetSpeech()
                assert(line.Speaker.IsValid)
            end)
            services.RunService.PreRender:Connect(function()
                if line and sound.IsVoiceDone(line.Speaker) then
                    sound.StopVoice(line.Speaker)
                    interaction:FinishSpeech(line.Revision)
                    line = nil
                end
            end)
        )", "test" });
        Runtime client(Role::Client, bundle);
        client.bindWorld(world, player.mId);
        client.registerService(Role::Client, "Test", registerSoundService);
        client.start();

        // Travel can invalidate the cached speaker before the next frame.
        world->remove("outside");
        client.step(0.016);
        if (world->mFinishedSpeech != 1)
            return 1;

        // The same callback must still process the next cell's speaker.
        world->mFinishedSpeech.reset();
        client.step(0.016);
        if (world->mFinishedSpeech)
            return 1;
        player.mSpeech = Speech{ 2, "inside", "inside.wav", "Inside" };
        world->put(player);
        client.step(0.016);
        return world->mFinishedSpeech == 2 ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
