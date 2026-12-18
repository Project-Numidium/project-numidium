declare extern type BirthSignRecord extends Record with
    read Description: string
    read Texture: string
    read Spells: {string}
end
