--- Present only when this scope registers Morrowind services.
export type MorrowindServices = {
    ActorService: MorrowindActorService?,
    CharacterService: MorrowindCharacterService?,
    MWScriptService: MWScriptService?,
    InteractionService: InteractionService?,
    InteractionViewService: InteractionViewService?,
    InventoryViewService: InventoryViewService?,
    CombatService: CombatService?,
    CommandService: CommandService?,
    MapService: MapService?,
    WeatherService: WeatherService?,
}
