--- Available in the world UI. Appearance IDs refer to records in the active TES3 content.
export type MorrowindCharacterService = {
    --- Local preview of the current character creation choices. Only available during review.
    GetCharacterReview: (self: MorrowindCharacterService) -> MorrowindCharacterReview?,
    --- Previously confirmed custom class, while editing the player's class.
    GetCustomClass: (self: MorrowindCharacterService) -> MorrowindCustomClass?,
    --- Birthsigns and their spells in the active TES3 content. Texture and icon paths are VFS paths.
    GetBirthSigns: (self: MorrowindCharacterService) -> { MorrowindBirthSign },
    GetAttributes: (self: MorrowindCharacterService) -> { { Id: string, Name: string, Description: string, Icon: string } },
    GetSkills: (self: MorrowindCharacterService) -> { {
        Id: string, Name: string, Description: string, Icon: string,
        GoverningAttribute: string, Specialization: string,
    } },
    GetRaces: (self: MorrowindCharacterService) -> { MorrowindRace },
    GetAppearance: (self: MorrowindCharacterService) -> { Race: string, Female: boolean, Head: string, Hair: string },
    --- Assign the second result to ImageLabel.Source.
    CreateHeadPreview: (self: MorrowindCharacterService) -> (HeadPreview, ImageResource),
}
