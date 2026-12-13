export type L10NService = {
    GetContext: (name: string, fallbackLocale: string?) -> Translate,
    GetAvailableLocales: (self: L10NService) -> { Locale },
}
