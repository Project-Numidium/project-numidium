--- GetFallbackString is available at application startup. Other methods require RunService.ContentLoaded.
export type L10NService = {
    GetContext: (name: string, fallbackLocale: string?) -> Translate,
    GetGameString: (self: L10NService, key: string, fallback: string) -> string,
    --- Read a string fallback from the active configuration. Missing values return an empty string.
    GetFallbackString: (self: L10NService, key: string) -> string,
    GetAvailableLocales: (self: L10NService) -> { Locale },
}
