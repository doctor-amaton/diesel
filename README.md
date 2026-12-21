# diesel

diesel is a native UI engine: a from-the-ground-up rebuild of the diesel UI
library, designed for GPU rendering, a proper compositor, and true transparent
windows. It is the interface layer for Linux Impala.

**Status:** early bootstrap. The engine is being rebuilt from scratch around
[Skia](https://skia.org/) for rendering and text, a real compositor for correct
layering and 3D ordering, and a hand-rolled windowing system for transparent,
DPI-aware windows.

## Building

diesel is built with **vcpm**, a package-aware build orchestrator for C++:

```sh
vcpm install   # fetch and build dependencies into .dependencies/
vcpm test      # run the test suite
```

Build outputs land in `.build/`; dependencies land in `.dependencies/`. Neither
is tracked by git.

## License

Apache License 2.0 — see [LICENSE](LICENSE) and [NOTICE](NOTICE).