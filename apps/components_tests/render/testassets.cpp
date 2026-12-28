#include <components/misc/pathhelpers.hpp>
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
        unsigned decoded = 0, failed = 0, models = 0;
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
                        check(*nif != nullptr, "Missing NIF");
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
        std::cout << path << " textures=" << decoded << " failed=" << failed << " models=" << models << '\n';
        check((decoded || models) && !failed, "Archive asset failures");
    }
}

int main(int argc, char** argv)
{
    try
    {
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
