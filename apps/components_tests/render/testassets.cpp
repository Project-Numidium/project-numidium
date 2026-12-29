#include <components/misc/pathhelpers.hpp>
#include <components/nif/renderdata.hpp>
#include <components/render/hierarchy.hpp>
#include <components/render/image.hpp>
#include <components/render/scene.hpp>
#include <components/render/texture.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/model.hpp>
#include <components/vfs/bsaarchive.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
    void check(bool valid, const char* error)
    {
        if (!valid)
            throw std::runtime_error(error);
    }

    void put(std::vector<char>& data, std::size_t pos, unsigned value)
    {
        for (unsigned i = 0; i < 4; ++i)
            data.at(pos + i) = static_cast<char>(value >> (8 * i));
    }

    void truncated(const std::vector<char>& data, std::string_view ext)
    {
        try
        {
            Render::decodeTexture(std::span(data).first(data.size() - 1), ext);
        }
        catch (const std::runtime_error&)
        {
            return;
        }
        throw std::runtime_error("Accepted truncated image");
    }

    void hierarchy()
    {
        Render::Hierarchy scene;
        auto& nodes = scene.mNodes;
        nodes.resize(5);
        scene.mRoots = { 0 };
        nodes[0].mChildren = { { 1 }, { 2 }, { 4, false } };
        nodes[1].mChildren = { { 3 } };
        nodes[2].mChildren = { { 3 } };
        nodes[1].mMask = 1;
        nodes[2].mMask = 2;
        nodes[0].mSurface = std::make_unique<Render::Surface>();
        nodes[0].mSurface->mBlend = true;
        nodes[0].mSurface->mCutoff = .25f;
        nodes[1].mSurface = std::make_unique<Render::Surface>();
        nodes[1].mSurface->mBlend = false;
        nodes[0].mLocal.emplace(1.)[3].x = 100;
        nodes[1].mLocal.emplace(1.)[0].x = -2;
        nodes[2].mLocal.emplace(1.)[3].x = 8;
        nodes[2].mAbsolute = true;
        nodes[3].mLocal.emplace(1.)[3].x = 3;
        std::vector<double> positions;
        const auto visit = [&](size_t i, Render::ScenePath path, const glm::dmat4& world) {
            check(i != 4, "Disabled branch was visited");
            if (i == 3)
            {
                positions.push_back(world[3].x);
                const auto surface = Render::resolveSurface(path);
                check(surface.mBlend == (path[1] == &nodes[2]) && surface.mCutoff == .25f, "Material inheritance");
            }
        };
        scene.traverse(visit);
        check(positions == std::vector<double>{ 94., 11. }, "Shared subtree lost per-instance transforms");
        scene.mMask = 2;
        positions.clear();
        scene.traverse(visit);
        check(positions == std::vector<double>{ 11. }, "Mask did not hide the mirrored subtree");
        auto triangle = std::make_shared<Render::Mesh>();
        triangle->mPositions = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
        triangle->mIndices = { 0, 1, 2 };
        triangle->mSkin.emplace().setInfluences(std::vector<Render::Skin::Weights>(3, { { 0, 1.f } }));
        nodes[3].mMesh = triangle;
        nodes[3].mDeformation = std::make_unique<Render::Deformation>();
        nodes[3].mDeformation->mPose.emplace_back(1.f)[3].z = 5;
        auto hit = Render::pick(scene, { 11.2, .3, 6. }, { 11.2, .3, 2. });
        check(hit && hit->mPath == std::vector<size_t>{ 0, 2, 3 } && hit->mFraction == .25, "Skinned picking");
        check(!Render::pick(scene, { 11.2, .3, 6. }, { 11.2, .3, 5.5 }), "Hit beyond segment");
        triangle->mPositions.insert(triangle->mPositions.end(), { { 0, 0, 4 }, { 1, 0, 4 }, { 0, 1, 4 } });
        triangle->mIndices.insert(triangle->mIndices.end(), { 3, 4, 5 });
        const auto hits = Render::intersections(scene, { 11.2, .3, 6. }, { 11.2, .3, 2. });
        check(hits.size() == 2 && hits[0].mFirstVertex == 0 && hits[1].mFirstVertex == 3,
            "Paged triangle ranges were lost");
        nodes[3].mChildren.push_back({ 0 });
        bool rejected = false;
        try
        {
            scene.traverse(visit);
        }
        catch (const std::runtime_error&)
        {
            rejected = true;
        }
        check(rejected, "Accepted scene cycle");
        Render::Deformation deformation;
        deformation.mPositions.resize(1);
        Render::Mesh face;
        face.mPositions = deformation.mPositions;
        face.mMorphs = { { { 0, 1, 0 } }, { { 1, 2, 3 } } };
        deformation.morph(face, std::array{ 1.f, .5f });
        check(deformation.mPositions.front() == glm::vec3(.5f, 2.f, 1.5f), "Morph offsets");
        deformation.morph(face, std::array{ 1.f, 0.f });
        check(deformation.mPositions.front() == glm::vec3(0, 1, 0), "Morph reset");
    }

    void textures()
    {
        std::vector<char> dds(128 + 24);
        put(dds, 0, 0x20534444);
        put(dds, 4, 124);
        put(dds, 12, 4);
        put(dds, 16, 4);
        put(dds, 28, 3);
        put(dds, 76, 32);
        put(dds, 80, 4);
        put(dds, 84, 0x31545844);
        auto blocks = Render::decodeTexture(dds, "dds");
        check(blocks.mFormat == Render::TextureFormat::BC1 && blocks.mPixels.size() == 24
                && blocks.mMipOffsets == std::vector<unsigned>{ 8, 16 },
            "DDS small mip levels");
        dds[132] = 3;
        check(Render::decodeTexture(dds, "dds").mFormat == Render::TextureFormat::BC1Alpha, "DXT1 alpha");
        truncated(dds, "dds");
        dds.resize(132);
        put(dds, 12, 1);
        put(dds, 16, 2);
        put(dds, 28, 1);
        put(dds, 80, 0x40);
        put(dds, 88, 16);
        put(dds, 92, 0xf800);
        put(dds, 96, 0x7e0);
        put(dds, 100, 31);
        put(dds, 128, 0x07e0f800);
        check(Render::decodeTexture(dds, "dds").mPixels == std::vector<std::uint8_t>{ 255, 0, 0, 255, 0, 255, 0, 255 },
            "RGB565 masks");

        std::vector<char> tga(22);
        tga[2] = 2;
        tga[12] = 1;
        tga[14] = 2;
        tga[16] = 16;
        tga[17] = 1;
        put(tga, 18, 0x7c00001f);
        const auto image = Render::decodeTexture(tga, "targa");
        check(
            image.mPixels == std::vector<std::uint8_t>{ 255, 0, 0, 255, 0, 0, 255, 255 }, "16-bit TGA origin or alpha");
        truncated(tga, "tga");
        tga.resize(23);
        tga[1] = 1;
        tga[2] = 9;
        tga[5] = 1;
        tga[7] = 24;
        tga[16] = 8;
        put(tga, 18, 0x81ff007f);
        tga[22] = 0;
        check(Render::decodeTexture(tga, "tga").mPixels
                == std::vector<std::uint8_t>{ 255, 0, 127, 255, 255, 0, 127, 255 },
            "Palette RLE TGA");

        std::vector<char> ktx(76);
        std::copy_n("\xABKTX 11\xBB\r\n\x1A\n", 12, ktx.begin());
        put(ktx, 12, 0x04030201);
        put(ktx, 16, 0x1401);
        put(ktx, 20, 1);
        put(ktx, 24, 0x1908);
        put(ktx, 28, 0x8058);
        put(ktx, 36, 1);
        put(ktx, 40, 2);
        put(ktx, 52, 1);
        put(ktx, 56, 1);
        put(ktx, 64, 8);
        put(ktx, 68, 0xff0000ff);
        put(ktx, 72, 0xffff0000);
        check(Render::decodeTexture(ktx, "ktx").mPixels == image.mPixels, "KTX pixel layout");
        truncated(ktx, "ktx");

        std::array<std::uint32_t, 256> palette{};
        palette[1] = 0x44332211;
        const std::array<std::uint8_t, 3> indices{ 1, 0, 1 };
        Render::ImageView view{ Render::PixelFormat::PaletteAlpha, 1, { { 2, 1, 0 }, { 1, 1, 2 } }, indices, palette };
        const auto indexed = Render::embeddedTexture(view);
        check(indexed && indexed->mMipOffsets == std::vector<unsigned>{ 8 } && indexed->mPixels[11] == 0x44,
            "Embedded palette mip");
        view.mLevels[1].mOffset = 3;
        check(!Render::embeddedTexture(view), "Truncated embedded texture");
    }

    void archive(const char* path)
    {
        VFS::Manager vfs;
        vfs.addArchive(VFS::makeBsaArchive(path, nullptr));
        vfs.buildIndex();
        Resource::ImageManager images(&vfs, 0);
        Resource::NifFileManager nifs(&vfs, nullptr);
        Resource::SptFileManager trees(&vfs, 0);
        unsigned decoded = 0, failed = 0, models = 0, immutable = 0;
        for (auto name : vfs.getRecursiveDirectoryIterator())
        {
            const auto ext = Misc::getFileExtension(name.value());
            if (ext == "dds" || ext == "tga" || ext == "bmp" || ext == "png" || ext == "jpg" || ext == "ktx")
            {
                const auto image = images.getImage(name);
                if (image == images.getWarningImage())
                {
                    ++failed;
                    std::cerr << "Failed to decode " << name.value() << '\n';
                }
                else
                {
                    check(images.getImage(name) == image, "Decoded image not cached");
                    ++decoded;
                }
                images.clearCache();
            }
            if (ext == "nif" || ext == "spt" || ext == "dae")
            {
                try
                {
                    const auto asset = Resource::readModel(name, vfs, nifs, trees);
                    if (auto* nif = std::get_if<Nif::NIFFilePtr>(&asset))
                    {
                        check(*nif != nullptr, "Missing NIF");
                        if (const auto model = Nif::staticModel(**nif))
                        {
                            for (int axis = 0; axis < 3; ++axis)
                                check(model->mMin[axis] <= model->mMax[axis], "Invalid native model bounds");
                            ++immutable;
                        }
                        const auto scene = Nif::describeHierarchy(**nif);
                        scene.traverse([](size_t, Render::ScenePath, const glm::dmat4& world) {
                            for (int i = 0; i < 4; ++i)
                                for (int j = 0; j < 4; ++j)
                                    check(std::isfinite(world[i][j]), "Invalid scene transform");
                        });
                    }
                    if (auto* tree = std::get_if<Spt::SPTFilePtr>(&asset))
                        check(*tree != nullptr, "Missing SpeedTree");
                    ++models;
                }
                catch (const std::exception& error)
                {
                    std::cerr << name.value() << ": " << error.what() << '\n';
                    ++failed;
                }
                nifs.clearCache();
                trees.clearCache();
            }
        }
        std::cout << path << " textures=" << decoded << " failed=" << failed << " models=" << models
                  << " immutable=" << immutable << '\n';
        check((decoded || models) && !failed, "Archive asset failures");
    }
}

int main(int argc, char** argv)
{
    try
    {
        hierarchy();
        textures();
        for (int i = 1; i < argc; ++i)
            archive(argv[i]);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
