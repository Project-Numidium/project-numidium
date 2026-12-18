declare extern type AttributeStat with
    --- SERVER may set the base without removing active modifiers.
    Base: number?
    read Modified: number?
    read Changed: Signal<>
end
