declare extern type MorrowindActorStats with
    --- SERVER may assign a positive integer.
    Level: number?
    read LevelProgress: number?
    read CanLevelUp: boolean?
    read Health: VitalStat
    read Magicka: VitalStat
    read Fatigue: VitalStat
    read Attributes: MorrowindAttributes
    read Skills: MorrowindSkills
    --- SERVER only. Controls attributes, skills, progression and current fatigue within the actor's audience.
    --- Default is owner-only for player characters and server-only for NPCs and creatures.
    function SetReplicationScope(self, scope: ReplicationScope): ()
end
