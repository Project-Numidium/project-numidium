# Project Numidium Docs

Angular documentation for Project Numidium and the new Luau API spec.

## Generating the Luau Spec JSON for Use in the Docs

From the repository root:
```
npm --prefix luau-spec run build
```

This will output files into `luau-spec/dist`. This uses the `apps/luau-spec-export` application, which should be compiled first.

## Running the Development Server
Since this is Angular, `cd` into this `docs-v2` directory and run:
```
npm i
```

Then
```
npx ng serve
```

## Building for Production
```
npx ng build
```