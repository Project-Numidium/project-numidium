export type VFSService = {
    FileExists: (path: string) -> boolean,
    ListFiles: (directory: string) -> {string},
}
