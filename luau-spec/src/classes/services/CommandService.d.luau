--- SERVER only. Commands are reachable from the private world console only.
export type CommandService = {
    RegisterCommand: (self: CommandService, command: {
        Name: string,
        Description: string,
        Target: string?,
        --- Include the target in the reply for client-side asset inspection.
        InspectTarget: boolean?,
        Arguments: {{Name: string, Type: ("String" | "Number" | "Integer")?, Optional: boolean?}}?,
        Execute: (context: {Player: Player, Actor: Actor, Target: Object}, ...any) -> any,
    }) -> (),
}
