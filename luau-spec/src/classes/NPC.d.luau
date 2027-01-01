declare extern type NPC extends Actor with
    read Record: (NPCRecord | TES4NPCRecord)?
end
