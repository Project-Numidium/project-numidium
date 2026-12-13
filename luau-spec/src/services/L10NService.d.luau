export type Locale = { Code: string, DisplayName: string }

export type Translate = (key: string, args: { [string]: string | number | boolean }?) -> string

export type L10NService = {
    GetContext: (name: string, fallbackLocale: string?) -> Translate,
    GetAvailableLocales: (self: L10NService) -> { Locale },
}
