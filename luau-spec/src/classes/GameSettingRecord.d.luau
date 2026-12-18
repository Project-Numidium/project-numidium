declare extern type GameSettingRecord extends Record with
    read Value: (string | number)?
end
