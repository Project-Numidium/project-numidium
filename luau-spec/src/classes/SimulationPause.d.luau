--- A private simulation resumes once all pause requests have been released.
export type SimulationPause = {
    --- Releases this request. Calling Release more than once is harmless.
    Release: (self: SimulationPause) -> (),
}
