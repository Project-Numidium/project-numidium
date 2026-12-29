#include <components/resource/animation.hpp>
#include <gtest/gtest.h>

namespace Resource
{
    TEST(AnimationTrack, interpolatesLocalTimeAndNonUniformScale)
    {
        auto clips = std::make_shared<Clips>();
        auto& clip = clips->emplace_back();
        clip.mStart = 1.f;
        clip.mStop = 2.f;
        auto& keys = clip.mChannels["root"];
        keys.emplace_back(0.f, TransformSample{});
        keys.emplace_back(1.f, TransformSample{ { 1, 1, 1 }, { 1, 0, 0, 0 }, { 1, 3, 5 } });
        AnimationTrack track(clips, "root");
        glm::dvec3 scale(1.);
        const auto sample = track.sample(1.5f, scale);
        ASSERT_TRUE(sample.mTranslation);
        EXPECT_EQ(*sample.mTranslation, glm::vec3(0.5f));
        EXPECT_EQ(track.translation(1.5f), *sample.mTranslation);
        EXPECT_EQ(scale, glm::dvec3(1, 2, 3));
        EXPECT_EQ(track.translation(2), glm::vec3(1));
        EXPECT_EQ(track.translation(3), glm::vec3(0));
        EXPECT_FALSE(track.sample(0, scale).mRotation);
        EXPECT_EQ(AnimationTrack(clips, "missing").translation(1.5f), glm::vec3(0));
        EXPECT_EQ(AnimationTrack(std::make_shared<Clips>(), "root").translation(1.5f), glm::vec3(0));
    }
}
