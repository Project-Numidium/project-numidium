declare extern type ItemRecord extends WorldObjectRecord with
    read Weight: number
    read Value: number
    read Icon: string
    --- TES4 item category (record signature) and base quest flag.
    read ItemType: string?
    read QuestItem: boolean?
end
