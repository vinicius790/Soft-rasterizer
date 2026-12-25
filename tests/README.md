# Test layout

- `unit/`: fast tests of mathematical and framebuffer primitives.
- `integration/`: rendering pipeline, assets, importers, serialization and optional optimization integration.
- `fuzz/`: libFuzzer entry points and the OBJ seed corpus under `corpus/obj/`. Copy the corpus to a temporary directory before local fuzzing because libFuzzer may add or minimize files.
- `fixtures/`: stable binary fixtures used by deterministic checks.
- `support/`: small language-level test helpers.
- `python/`: Python standard-library checks, registered with CTest when an interpreter is available.
- `package_consumer/`: a separate CMake project that validates installed package usage.

Test names and target definitions are maintained in this directory's `CMakeLists.txt`; the root project adds this directory only when testing or fuzzing is enabled.
