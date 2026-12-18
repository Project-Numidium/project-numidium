--- Read-only entry in the current account's private character list.
export type NetworkCharacter = {
    Id: string,
    Name: string,
    --- True for the character used when joining automatically.
    IsDefault: boolean,
    --- Selecting this character uses a compatible local save.
    IsPortable: boolean,
}
