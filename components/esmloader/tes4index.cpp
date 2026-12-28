#include "tes4index.hpp"

#include <algorithm>
#include <stdexcept>

#include <components/esm/format.hpp>
#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadcell.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadingr.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esm4/loadmisc.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadsoun.hpp>
#include <components/esm4/loadstat.hpp>
#include <components/esm4/loadweap.hpp>
#include <components/esm4/readerutils.hpp>
#include <components/files/conversion.hpp>
#include <components/files/openfile.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/toutf8/toutf8.hpp>

namespace EsmLoader
{
    namespace
    {
        using namespace ESM4;

        template <class T>
        void readBase(Reader& reader, const Tes4Index& index, LuaV2::RecordCatalog& records,
            const LuaV2::RecordType& parent = LuaV2::worldObjectRecord)
        {
            static const std::string collection = ESM::printName(reader.hdr().record.typeId);
            static const LuaV2::RecordType type{ collection, parent.mClass, &parent };
            const auto id = index.key(reader.getFormIdFromHeader());
            if (reader.hdr().record.flags & Rec_Deleted)
            {
                records.erase(type, id);
                reader.skipRecordData();
                return;
            }
            reader.getRecordData();
            T value{};
            value.load(reader);
            LuaV2::RecordDefinition record{ &type, id };
            record.mFields["EditorId"] = value.mEditorId;
            if constexpr (requires { value.mFullName; })
                record.mName = value.mFullName;
            if constexpr (requires { value.mModel; })
                record.mModel = value.mModel.getOriginal();
            if constexpr (std::is_same_v<T, Armor>)
                record.mModel = value.mModelMaleWorld.empty() ? value.mModelFemaleWorld.getOriginal()
                                                              : value.mModelMaleWorld.getOriginal();
            if constexpr (requires { value.mScriptId; })
                if (value.mScriptId.mIndex)
                    record.mFields["ScriptId"] = index.key(value.mScriptId);
            if constexpr (std::is_same_v<T, Light>)
            {
                record.mFields["Color"] = double(value.mData.colour);
                record.mFields["Radius"] = double(value.mData.radius);
                record.mFields["Flags"] = double(value.mData.flags);
            }
            if constexpr (std::is_same_v<T, Npc>)
            {
                for (float valueSym : value.mSymShapeModeCoefficients)
                    record.mArrays["SymmetricShapeWeights"].emplace_back(double(valueSym));
                for (float valueAsym : value.mAsymShapeModeCoefficients)
                    record.mArrays["AsymmetricShapeWeights"].emplace_back(double(valueAsym));
            }
            if constexpr (std::is_same_v<T, Sound>)
                record.mFields["File"] = value.mSoundFile;
            if constexpr (std::is_same_v<T, Door>)
            {
                if (value.mOpenSound.mIndex)
                    record.mFields["OpenSoundId"] = index.key(value.mOpenSound);
                if (value.mCloseSound.mIndex)
                    record.mFields["CloseSoundId"] = index.key(value.mCloseSound);
            }
            records.insert(std::move(record));
        }

        void readResponses(Reader& reader, const Tes4Index& index, LuaV2::RecordCatalog& records)
        {
            static constexpr LuaV2::RecordType type{ "INFO", "DialogueInfoRecord", &LuaV2::recordBase };
            const auto id = index.key(reader.getFormIdFromHeader());
            if (reader.hdr().record.flags & Rec_Deleted)
            {
                records.erase(type, id);
                reader.skipRecordData();
                return;
            }
            reader.getRecordData();
            LuaV2::RecordDefinition record{ &type, id };
            auto& responses = record.mArrays["Responses"];
            while (reader.getSubRecordHeader())
            {
                if (reader.subRecordHeader().typeId == ESM::fourCC("NAM1"))
                {
                    std::string text;
                    reader.getLocalizedString(text);
                    responses.emplace_back(std::move(text));
                }
                else
                    reader.skipSubRecordData();
            }
            records.insert(std::move(record));
        }

        void readCell(Reader& reader, Tes4Index& index)
        {
            const auto id = reader.getFormIdFromHeader();
            if (reader.hdr().record.flags & Rec_Deleted)
            {
                index.mInteriors.erase(id);
                reader.skipRecordData();
                return;
            }
            reader.getRecordData();
            Cell cell{};
            cell.load(reader);
            if (cell.isExterior())
            {
                index.mInteriors.erase(id);
                return;
            }
            Tes4Interior interior{ cell.mEditorId, cell.mFullName, cell.mLighting };
            if (cell.mCellFlags & CELL_HasWater)
                interior.mWater = cell.mWaterHeight;
            index.mInteriors.insert_or_assign(id, std::move(interior));
        }

        bool readRecord(Reader& reader, Tes4Index& index, LuaV2::RecordCatalog& records, std::size_t file,
            bool interiors, bool worldGroup)
        {
            const auto& header = reader.hdr().record;
            switch (header.typeId)
            {
                case REC_INFO:
                    readResponses(reader, index, records);
                    break;
                case REC_CELL:
                    if (!interiors || worldGroup)
                        return false;
                    readCell(reader, index);
                    break;
                case REC_REFR:
                case REC_ACHR:
                case REC_ACRE:
                case REC_PGRD:
                {
                    if (!interiors)
                        return false;
                    const auto id = reader.getFormIdFromHeader();
                    const auto& group = reader.grp();
                    if (group.type != Grp_CellPersistentChild && group.type != Grp_CellTemporaryChild
                        && group.type != Grp_CellVisibleDistChild && group.type != Grp_CellChild)
                        throw std::runtime_error("Missing cell group for " + index.key(id));
                    // ReaderUtils already remapped the group label. Overrides need not repeat the parent CELL.
                    const auto cell = ESM::FormId::fromUint32(group.label.value);
                    index.mLocations.insert_or_assign(id,
                        Tes4Location{ cell, file, reader.groupedRecordOffset(), header.typeId,
                            (header.flags & Rec_Deleted) != 0 });
                    return false;
                }
                case REC_STAT:
                    readBase<Static>(reader, index, records);
                    break;
                case REC_ACTI:
                    readBase<Activator>(reader, index, records);
                    break;
                case REC_DOOR:
                    readBase<Door>(reader, index, records);
                    break;
                case REC_LIGH:
                    readBase<Light>(reader, index, records);
                    break;
                case REC_CONT:
                    readBase<Container>(reader, index, records);
                    break;
                case REC_FURN:
                    readBase<Furniture>(reader, index, records);
                    break;
                case REC_NPC_:
                    readBase<Npc>(reader, index, records, LuaV2::actorRecord);
                    break;
                case REC_CREA:
                    readBase<Creature>(reader, index, records, LuaV2::actorRecord);
                    break;
                case REC_MISC:
                    readBase<MiscItem>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_WEAP:
                    readBase<Weapon>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_ARMO:
                    readBase<Armor>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_INGR:
                    readBase<Ingredient>(reader, index, records, LuaV2::itemRecord);
                    break;
                case REC_SOUN:
                    readBase<Sound>(reader, index, records, LuaV2::recordBase);
                    break;
                case REC_SBSP:
                case REC_ALCH:
                case REC_AMMO:
                case REC_APPA:
                case REC_BOOK:
                case REC_CLOT:
                case REC_FLOR:
                case REC_GRAS:
                case REC_KEYM:
                case REC_LVLC:
                case REC_LVLI:
                case REC_LVLN:
                case REC_SGST:
                case REC_SLGM:
                case REC_TREE:
                    if (interiors)
                    {
                        if (header.flags & Rec_Deleted)
                            index.mUnsupportedBases.erase(reader.getFormIdFromHeader());
                        else
                            index.mUnsupportedBases.insert_or_assign(reader.getFormIdFromHeader(), header.typeId);
                    }
                    return false;
                default:
                    return false;
            }
            return true;
        }
    }

    std::string Tes4Index::key(ESM::FormId id) const
    {
        return mNames.at(id.mContentFile) + ":" + ESM::FormId{ id.mIndex, 0 }.toString();
    }

    const Tes4Interior* Tes4Index::findCell(std::string_view name) const
    {
        const auto it = mCells.find(Misc::StringUtils::lowerCase(name));
        return it == mCells.end() ? nullptr : &mInteriors.at(it->second);
    }

    std::shared_ptr<const Tes4Index> loadTes4Index(std::span<const std::filesystem::path> files,
        const std::function<void(std::size_t, float)>& progress, bool interiors)
    {
        std::shared_ptr<Tes4Index> index;
        std::shared_ptr<LuaV2::RecordCatalog> records;
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        for (std::size_t file = 0; file < files.size(); ++file)
        {
            const auto& path = files[file];
            if (Misc::StringUtils::ciEqual(Files::pathToUnicodeString(path.extension()), ".nscripts"))
                continue;
            auto stream = Files::openBinaryInputFileStream(path);
            if (ESM::readFormat(*stream) != ESM::Format::Tes4)
            {
                if (index)
                    throw std::runtime_error("Mixed TES3 and TES4 world content is unsupported");
                return {};
            }
            if (!index)
            {
                if (files.size() > 255)
                    throw std::runtime_error("TES4 supports at most 255 content indices");
                index = std::make_shared<Tes4Index>();
                index->mFiles.assign(files.begin(), files.end());
                index->mNames.resize(files.size());
            }
            stream->seekg(0);
            const auto name = Misc::StringUtils::lowerCase(Files::pathToUnicodeString(path.filename()));
            Reader reader(std::move(stream), path, nullptr, &encoder.getStatelessEncoder());
            reader.setModIndex(static_cast<std::uint32_t>(file));
            reader.updateModIndices(index->mIndices);
            const auto format
                = ESM::getGameFormat(reader.esmVersion(), reader.headerFormVersion(), reader.getGameFiles(), {});
            if (format != ESM::GameFormat::TES4)
                throw std::runtime_error("Unsupported ESM4 game format for " + name);
            if (!records)
            {
                records = std::make_shared<LuaV2::RecordCatalog>(LuaV2::sessionRulesFor(format));
                index->mRecords = records;
                index->mMechanisms = records->sessionRules()->mechanisms();
            }
            reader.setGameFormat(format);
            index->mNames[file] = name;
            if (!index->mIndices.emplace(name, static_cast<int>(file)).second)
                throw std::runtime_error("Duplicate TES4 plugin " + name);
            bool worldGroup = false;
            std::size_t count = 0;
            ReaderUtils::readAll(
                reader,
                [&](Reader& source) {
                    if (progress && ++count % 1024 == 0)
                        progress(file, static_cast<float>(source.getFileOffset()) / source.getFileSize());
                    return readRecord(source, *index, *records, file, interiors, worldGroup);
                },
                [&](Reader& source) {
                    if (source.hdr().group.type == Grp_RecordType)
                        worldGroup = source.hdr().group.label.value == REC_WRLD;
                });
            if (progress)
                progress(file, 1.f);
        }
        if (!index)
            return {};
        for (const auto& [id, location] : index->mLocations)
            if (auto it = index->mInteriors.find(location.mCell); it != index->mInteriors.end())
                it->second.mChildren.push_back(id);
        for (auto& [id, cell] : index->mInteriors)
        {
            const auto key = index->key(id);
            index->mCells.emplace(key, id);
            if (cell.mEditorId.empty())
                cell.mEditorId = key;
            else
                index->mCells.insert_or_assign(Misc::StringUtils::lowerCase(cell.mEditorId), id);
            std::ranges::sort(cell.mChildren, [&](ESM::FormId a, ESM::FormId b) {
                if (a.mContentFile != b.mContentFile)
                    return index->mNames[a.mContentFile] < index->mNames[b.mContentFile];
                return a.mIndex < b.mIndex;
            });
        }
        return index;
    }
}
