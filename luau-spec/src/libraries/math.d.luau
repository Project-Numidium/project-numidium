--- Mathematical constants, numeric operations and random values.
declare math: {
    --- Euler's number, the base of the natural logarithm.
    e: number,

    --- Positive infinity.
    huge: number,

    --- A not-a-number value. Use math.isnan to test for it.
    nan: number,

    --- The golden ratio.
    phi: number,

    --- The ratio of a circle's circumference to its diameter.
    pi: number,

    --- The positive square root of two.
    sqrt2: number,

    --- The number of radians in a full turn.
    tau: number,

    --- Returns the absolute value.
    abs: (x: number) -> number,

    --- Returns the inverse cosine in radians.
    acos: (x: number) -> number,

    --- Returns the inverse sine in radians.
    asin: (x: number) -> number,

    --- Returns the inverse tangent in radians.
    atan: (x: number) -> number,

    --- Returns the angle of the point (x, y) in radians, accounting for its quadrant.
    atan2: (y: number, x: number) -> number,

    --- Rounds up to the nearest integer.
    ceil: (x: number) -> number,

    --- Limits a value to the inclusive range from minimum to maximum.
    clamp: (value: number, minimum: number, maximum: number) -> number,

    --- Returns the cosine of an angle in radians.
    cos: (radians: number) -> number,

    --- Returns the hyperbolic cosine.
    cosh: (x: number) -> number,

    --- Converts radians to degrees.
    deg: (radians: number) -> number,

    --- Raises Euler's number to the given power.
    exp: (x: number) -> number,

    --- Rounds down to the nearest integer.
    floor: (x: number) -> number,

    --- Returns the remainder after division with the quotient truncated toward zero.
    fmod: (x: number, divisor: number) -> number,

    --- Splits a number into a fraction and a base-two exponent.
    frexp: (x: number) -> (number, number),

    --- Returns true for numbers other than infinities and NaN.
    isfinite: (x: number) -> boolean,

    --- Returns true for positive or negative infinity.
    isinf: (x: number) -> boolean,

    --- Returns true for NaN.
    isnan: (x: number) -> boolean,

    --- Multiplies a fraction by two raised to the given exponent.
    ldexp: (fraction: number, exponent: number) -> number,

    --- Interpolates linearly from a at t = 0 to b at t = 1.
    lerp: (a: number, b: number, t: number) -> number,

    --- Returns the logarithm in the given base, defaulting to the natural logarithm.
    log: (x: number, base: number?) -> number,

    --- Returns the base-ten logarithm.
    log10: (x: number) -> number,

    --- Maps a value linearly from one range to another without clamping.
    map: (value: number, inMin: number, inMax: number, outMin: number, outMax: number) -> number,

    --- Returns the largest argument.
    max: (first: number, ...number) -> number,

    --- Returns the smallest argument.
    min: (first: number, ...number) -> number,

    --- Returns the integer and fractional parts, truncating toward zero.
    modf: (x: number) -> (number, number),

    --- Samples Perlin noise. Omitted coordinates default to zero.
    noise: (x: number, y: number?, z: number?) -> number,

    --- Raises the base to the given exponent.
    pow: (base: number, exponent: number) -> number,

    --- Converts degrees to radians.
    rad: (degrees: number) -> number,

    --- Returns a fraction in [0, 1) or an integer within inclusive bounds. A single bound starts at 1.
    random: (() -> number)
        & ((maximum: number) -> number)
        & ((minimum: number, maximum: number) -> number),

    --- Numidium seeds the generator at startup. Calls from scripts have no effect.
    randomseed: (seed: number) -> (),

    --- Rounds to the nearest integer, breaking ties away from zero.
    round: (x: number) -> number,

    --- Returns -1 for negative numbers, 1 for positive numbers and 0 for zero.
    sign: (x: number) -> number,

    --- Returns the sine of an angle in radians.
    sin: (radians: number) -> number,

    --- Returns the hyperbolic sine.
    sinh: (x: number) -> number,

    --- Returns the positive square root.
    sqrt: (x: number) -> number,

    --- Returns the tangent of an angle in radians.
    tan: (radians: number) -> number,

    --- Returns the hyperbolic tangent.
    tanh: (x: number) -> number,
}
