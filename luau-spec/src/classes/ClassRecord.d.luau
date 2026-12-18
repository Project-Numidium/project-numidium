declare extern type ClassRecord extends Record with
    read Description: string
    read Specialization: Specialization
    read FavoriteAttributes: {string}
    read MajorSkills: {string}
    read MinorSkills: {string}
    read IsPlayable: boolean
    read Services: number
end
