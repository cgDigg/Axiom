# 0.1.12

- Highlight gc in Axiom source and symbol files and suggest it in source completion.

# 0.1.11

- Highlight prefix const declarations and index both const spellings for completion.
- Highlight hexadecimal and octal integers, preserve decimal floats, and suppress identifier suggestions inside numeric literals.
- Add the ax-const snippet and SDK 1.20 diagnostic regressions.

# 0.1.10

- Complete remaining function modifiers before or after the return type, avoiding repeated modifiers and incompatible visibility suggestions.
- Keep AXI/dimport scalar-only headers; cover all 120 orders of public/static/inline/const/int for highlighting and signature/parameter suggestions.
- Validate return-type-first header suggestions in the VS Code extension host.

# 0.1.9

- Highlight $"text{expression}text" with source scopes inside expressions in both editors.
- Complete variables and members inside interpolation expressions, including unsaved and unfinished input.
- Preserve literal/escaped brace, nested string, comment and balanced-brace boundaries; validate LSP and host suggestions.
- Editor support only: compiler interpolation parsing, conversion and execution are not implemented by this update.

# 0.1.8

- Add shared LSP completion in VS Code and Visual Studio for keywords, types, annotations and current-buffer declarations.
- Suggest local variables, parameters, functions, namespaces, typed class members and dimport interfaces.
- Add nullable property suggestions, prefix text edits, scope and string/comment filtering, AXI scalar suggestions.
- Validate unsaved-buffer suggestions through LSP and the VS Code extension host; include the shared provider in both VSIX packages.

# 0.1.7

- Fix Windows PowerShell 5.1 build/package validation reading localized manifests with ANSI instead of UTF-8.

- Highlight nullable type suffixes, None and NullReferenceException in source files and nullable symbol signatures.
- Fix member .value highlighting while retaining the value declaration keyword.
- Add nullable function/check snippets and SDK 1.18 compiler and extension-host regressions.

# 0.1.6

- Add .axi interface type, localized labels, icons and signature highlighting in both editors.
- Validate saved AXI signatures through a private compiler import without executing libraries.
- Add AXI signature/import snippets and lib_name$function highlighting.
- Reject direct compile/run/AOT of declaration files and explain older SDK incompatibility.

# 0.1.5

- Highlight dimport interfaces and debug/hot/unhot/like/unlike annotations.
- Add inline asm/protection-stack highlighting and dedicated .axasm/.symbol grammars.
- Add VS Code snippets for dynamic interfaces, runtime import, protected locals and debug hot functions.
- Check all current opcode names and documented grammar boundaries with TextMate.

# 0.1.4

- Use resource icons for the extension and .ax/.axbin/.axasm/.symbol files in both editors.
- Add Chinese/English file type labels and an optional Axiom File Icons theme.
- Add per-user Windows registration and restore commands with original-value backups.

# 0.1.3

- Fix missing case keyword highlighting and add the pass statement in both editors.
- Test switch branches, identifier boundaries, strings and comments with TextMate.

# 0.1.2

- Resolve axiomc, axiom and axiom-aot from PATH by default.
- Add compile, run and AOT task commands with input, cancellation and compiler diagnostics.
- Stop the command chain on compilation failure; preserve explicit tool overrides.

# 0.1.1

- Highlight variable declarations/references, members and other identifiers.
- Highlight function declarations/generic calls, imported libraries and namespaces.
- Add real TextMate tokenization tests shared by both editors.

# 0.1.0

- Replace Hello World with the Axiom language client.
- Add .ax syntax highlighting and compiler diagnostics on open/save.
- Share grammar and language server with the Visual Studio extension.
