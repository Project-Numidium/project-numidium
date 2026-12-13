#include "interiordoor.hpp"

#include <fstream>
#include <map>
#include <set>
#include <stdexcept>

#include <components/esm/format.hpp>
#include <components/esm3/esmreader.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/readerscache.hpp>
#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/misc/strings/algorithm.hpp>

namespace EsmLoader
{
    ESM::FormId loadInteriorDoor(std::span<const std::filesystem::path> content, std::string_view cellName)
    {
        if (content.empty() || content.size() > 255)
            throw std::runtime_error("Select between 1 and 255 content files");
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        ESM::ReadersCache readers;
        const auto requestedCell = ESM::RefId::stringRefId(cellName);
        std::set<ESM::RefId> doorRecords;
        std::map<ESM::FormId, ESM::RefId> references;
        bool foundCell = false;
        for (std::size_t index = 0; index < content.size(); ++index)
        {
            const auto& path = content[index];
            if (Misc::StringUtils::ciEqual(Files::pathToUnicodeString(path.extension()), ".omwscripts"))
                continue;
            auto stream = Files::openBinaryInputFileStream(path);
            if (ESM::readFormat(*stream) != ESM::Format::Tes3)
                throw std::runtime_error("The headless door loader currently requires TES3 plugins");
            stream->seekg(0);
            auto item = readers.get(index);
            auto& reader = *item;
            reader.setEncoder(&encoder);
            reader.open(std::move(stream), path);
            reader.setIndex(static_cast<int>(index));
            reader.resolveParentFileIndices(readers);
            for (std::size_t master = 0; master < reader.getGameFiles().size(); ++master)
            {
                if (reader.getParentFileIndices()[master] == reader.getIndex())
                    throw std::runtime_error("Missing or out-of-order master " + reader.getGameFiles()[master].name
                        + " for " + Files::pathToUnicodeString(path));
            }

            while (reader.hasMoreRecs())
            {
                const auto name = reader.getRecName();
                reader.getRecHeader();
                bool deleted = false;
                if (name == "DOOR")
                {
                    ESM::Door door;
                    door.load(reader, deleted);
                    if (deleted || !door.mScript.empty())
                        doorRecords.erase(door.mId);
                    else
                        doorRecords.insert(door.mId);
                }
                else if (name == "CELL")
                {
                    ESM::Cell cell;
                    cell.loadNameAndData(reader, deleted);
                    if (cell.mId != requestedCell || cell.isExterior())
                    {
                        reader.skipRecord();
                        continue;
                    }
                    if (deleted)
                    {
                        foundCell = false;
                        references.clear();
                        reader.skipRecord();
                        continue;
                    }
                    foundCell = true;
                    cell.loadCell(reader, false);
                    ESM::CellRef reference;
                    if (reader.isNextSub("NAM0"))
                        reader.skipHSub();
                    while (ESM::Cell::getNextRef(reader, reference, deleted))
                    {
                        const auto id = reference.mRefNum;
                        if (deleted || reference.mTeleport || reference.mIsLocked || !reference.mTrap.empty())
                            references.erase(id);
                        else if (id.mIndex != 0 && id.mIndex <= 0x00ffffff)
                            references.insert_or_assign(id, reference.mRefID);
                    }
                    reader.skipRecord();
                }
                else
                    reader.skipRecord();
            }
        }
        if (!foundCell)
            throw std::runtime_error("Could not find the requested interior in the selected content");
        for (const auto& [id, base] : references)
        {
            if (doorRecords.contains(base))
                return id;
        }
        throw std::runtime_error("The requested interior has no eligible swinging door");
    }
}
