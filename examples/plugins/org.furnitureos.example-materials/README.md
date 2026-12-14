# Example plugin: generic boards and edge bands

A declarative data plugin (ADR-0007 phase 1, no code is executed) contributing one `.foslib` library with
generic materials and edge bands. Plugin id `org.furnitureos.example-materials`, version 1.0.0, licence
CC0-1.0, requires application version 0.1.0 or newer, permission `data`. It also carries a Ukrainian
display name (`localizedNames.uk`). Manifest: `plugin.json`.

## Contents

| Path | What |
|---|---|
| `plugin.json` | manifest; `contributes.libraries` lists `libraries/generic-boards.foslib` |
| `libraries/generic-boards.foslib` | 5 materials and 4 edge bands, no hardware |

Materials (sheet 2800 x 2070 mm): white melamine particleboard 18 mm, light grey melamine particleboard
18 mm, oak-decor melamine particleboard 18 mm (grain), raw MDF 19 mm, white HDF back panel 3 mm.
Edge bands (ABS, 22 mm wide): white 2 mm, white 0.8 mm, light grey 2 mm, oak-decor 1 mm.

All entity ids are namespaced `org.furnitureos.example-materials:<local-id>`. The entries are **generic
and not real products**: no manufacturer, supplier or code, costs left at 0 (unknown), dimensions are
typical values.

## Regenerating the library

The library file is generated, not hand-written, so that its checksum is correct. The content is defined in
`src/plugins/tools/example_materials.cpp`:

    cmake --build <build> --target fos_plugins_make_example
    <build>/src/plugins/fos_plugins_make_example examples/plugins/org.furnitureos.example-materials

The test `ExamplePlugin.CommittedLibraryIsReproducible` fails if the committed file differs from a fresh
export; `ExamplePlugin.CommittedPluginLoadsThroughTheManager` loads the plugin through `PluginManager`.
See `docs/api/plugins.md` and `src/plugins/README.md`.
