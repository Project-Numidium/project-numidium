--- Create and control cooperative Luau threads.
declare coroutine: {
    --- Closes a suspended or dead coroutine and returns its success flag and any error.
    close: (co: thread) -> (boolean, any?),

    --- Creates a suspended coroutine that starts on its first resume.
    create: <A..., R...>(callback: (A...) -> R...) -> thread,

    --- Registers a callback for completion, failure or cancellation.
    finally: (co: thread, callback: (status: "finished" | "error" | "cancelled", ...any) -> ()) -> (),

    --- Returns whether the current thread can yield.
    isyieldable: () -> boolean,

    --- Starts or continues a coroutine. Returns true and its results, or false and an error.
    resume: (co: thread, ...any) -> (boolean, ...any),

    --- Returns the current coroutine, or nil on the main thread.
    running: () -> thread?,

    --- Returns the coroutine's execution state.
    status: (co: thread) -> "dead" | "running" | "normal" | "suspended",

    --- Returns a function that resumes the coroutine and propagates errors to the caller.
    wrap: <A..., R...>(callback: (A...) -> R...) -> ((A...) -> R...),

    --- Suspends the current coroutine and returns the arguments from the next resume.
    yield: (...any) -> ...any,
}
