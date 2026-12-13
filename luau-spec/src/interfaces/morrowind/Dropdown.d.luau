export type Picker<T> = {
    Root: Frame, Open: () -> (), SetValue: (value: T, fallback: string?) -> (), SetEnabled: (enabled: boolean) -> (),
}

export type Choices<T> = {
    Name: string,
    Parent: Widget?,
    Size: LayoutVector,
    Position: LayoutVector?,
    Choices: { { Name: string, Label: string, Value: T } },
    Select: (value: T, trigger: Widget) -> (),
}

export type Dropdown = { Add: <T>(options: Choices<T>) -> Picker<T>, Close: (restoreFocus: boolean?) -> boolean }
