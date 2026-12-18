declare extern type SkillRecord extends Record with
    read Description: string
    read Icon: string
    read AttributeId: string
    read Specialization: Specialization
    read UseValues: {number}
end
