declare extern type HeadPreview with
    --- Use a playable head and hair from the selected race and sex. An empty hair ID gives a bald preview.
    function SetAppearance(self, race: string, female: boolean, head: string, hair: string): ()
    function SetAngle(self, radians: number): ()
    function Destroy(self): ()
end
