declare extern type DialogueInfoRecord extends Record with
    read TopicId: string
    read Response: string
    read Sound: string
    read ActorId: string
end
