export type NetworkSession = {
    Name: string,
    Address: string,
    Port: number,
    IsHost: boolean,
    Players: { {Name: string, IsHost: boolean, IsLocal: boolean} },
}
