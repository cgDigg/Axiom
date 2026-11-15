# Axiom C extensions

Place a dynamic library and its declaration header in one import root:

```text
Clib/
├── sample.dll              # Windows
├── libsample.so            # Linux alternative
└── include/
    ├── object.hpp          # Stable Axiom ABI aliases
    └── sample.hpp          # Exported function declarations
```

Declarations must use `AXIOM_C_EXPORT` or an explicit `extern "C"`. Supported ABI types are `Axiom::Int`, `Float`, `Bool`, `Byte`, `Str`, `String` and `Void`. Keep exported names valid Axiom identifiers and use no more than four parameters per function.

Compile with `axiomc app.ax -I path/to/Clib`. Deploy the referenced DLL/so beside the generated `.axbin` file.
