#pragma once
#include "worldstore.hpp"

namespace Network
{
    void restoreInventories(Persistence::Store store, WorldSession& world, ContentMapping* mapping = nullptr);
    bool restoreCharacterInventory(Persistence::Store store, WorldSession& world, const ActivePlayer& player);
    void saveCharacterStacks(Persistence::Store store, CharacterId character, Persistence::Value::Array& items);
    void writeSimulation(Persistence::Store store, const WorldSession& world);
    void writePlayer(Persistence::Store store, const WorldSession& world, const ActivePlayer& player);
    void writeInventories(Persistence::Store store, const WorldSession& world);
}
