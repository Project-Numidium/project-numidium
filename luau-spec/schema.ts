export interface ApiSpec {
    schemaVersion: 1;
    declarations: Declaration[];
}

export interface Source {
    file?: string;
    line: number;
}

interface Named {
    name: string;
    source: Source;
    description?: string;
}

interface Generic {
    name: string;
    pack?: boolean;
    default?: Type;
}

interface Access {
    readOnly?: boolean;
    writeOnly?: boolean;
}

interface Indexer extends Access {
    key: Type;
    value: Type;
}

export interface Field extends Access {
    name: string;
    type: Type;
}

export interface Signature {
    generics?: Generic[];
    parameters: { name?: string; type: Type; description?: string }[];
    returns: Type[];
    returnDescription?: string;
}

export type Property = Named & Field;
export type Callable = Named & Signature & { overloads?: Signature[] };

export interface Members {
    properties: Property[];
    methods: Callable[];
    functions: Callable[];
    events: Property[];
    indexer?: Indexer;
}

interface Definition extends Named {
    kind: 'Global' | 'Namespace' | 'Service' | 'Object' | 'DataType' | 'Enum' | 'Type' | 'Library' | 'Interface';
    interfaceGroup?: string;
    extends?: string;
    exported?: boolean;
    generics?: Generic[];
    items?: string[];
}

export type Declaration = Definition & (Members | { type: Type });

export type Type =
    | { kind: 'Primitive'; name: string }
    | { kind: 'Reference'; name: string; prefix?: string; arguments?: Type[] }
    | { kind: 'Literal'; value: string | boolean }
    | { kind: 'Array' | 'Variadic'; element: Type }
    | { kind: 'Optional'; value: Type }
    | { kind: 'Union' | 'Intersection'; types: Type[] }
    | { kind: 'Table'; fields: Field[]; indexer?: Indexer }
    | ({ kind: 'Function' } & Signature)
    | { kind: 'GenericPack'; name: string }
    | { kind: 'Pack'; returns: Type[] };
