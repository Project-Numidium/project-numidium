# Luau Spec Files
Modular declaration files meant to be manually synchronized with the Luau C API spec.

Use node to build them into a single declaration file for use in the docs website generation and editor language servers.

```bash
npm run build
```

More commands found in package.json.

## Markdown Documentation
This directory also contains corresponding files to the Luau type declarations for further reading and documentation in `src-markdown`. The directory structure and file locations must match their `src` Luau declaration - just with the `.md` extension. 

The markdown's headings, however, have specific reserved formats that the markdown parses for the documentation website will use to properly place content in directed locations.

| Reserved heading | Description |
| --- | --- |
| `## Docs::AfterProperties` | Content following the properties summary. |
| `## Docs::AfterMethods` | Content following the methods summary. |
| `## Docs::AfterEvents` | Content following the events summary. |
| `## Docs::AfterFunctions` | Content following the functions summary. |
| `## Docs::AfterItems` | Content following the enum items summary. |
| `## Docs::AfterSummary` | Content following all summaries, before the separator. |
| `## Docs::BeforeMembers` | Content following the separator, before detailed member documentation. |
| `## Docs::AfterMembers` | Content following all detailed member documentation. |
| `## Member::{{Name}}` | Documentation for a property, method, event, function, or enum item. |
| `### Docs::Parameters` | Begins the parameter documentation for the current member. |
| `#### Parameter::{{Name}}` | Documentation for a specific parameter of the current member. |
| `### Docs::Returns` | Documentation for the current member's return values. |

Reserved headings are all optional. They're case-sensitive. They are not displayed as written and will be removed in the final result. Any content prior to the first heading is introductory content on the doc's reference page.

## Building JSON Using Luau Executable from Type Declarations
The JSON output is important as it's used in the docs to easily build the doc sidebar, references pages, whatever.

The `build.ts` will try and find the luau-spec-export executable in the following order:
- The `LUAU_SPEC_EXPORTER` environment variable path to the executable
- The path specified by the variable at the top of `build.ts` `localSpecExporterPath`
- `luau-spec-export` on the system PATH

## Luau LSP (Language Server)
This is used to validate the generated declarations, but isn't required. It'll just emit a warning if one isn't found. It tries to find the executable for the language server via:
- `LUAU_LSP` environment variable
- `luau-lsp` on the system PATH

Again, this one isn't required for building.