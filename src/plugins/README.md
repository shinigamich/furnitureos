<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# fos::plugins — declarative data plugins

Discovery, validation, loading, installing and removing of data plugins (ADR-0007 phase 1, safety model).
A plugin is a directory with a `plugin.json` manifest and the data files it lists: libraries (`.foslib`)
and components (`.foscomp`). **No plugin code is ever executed.** Specification of the manifest and the
behaviour: `docs/api/plugins.md`. A worked example is `examples/plugins/org.furnitureos.example-materials`.

Depends on `fos::core`, `fos::domain`, `fos::formats` and nlohmann_json (see MODULES.md).

| Header | Contents |
|---|---|
| `fos/plugins/semver.hpp` | `SemVer`, `parseSemVer()` (strict SemVer 2.0.0), `compare()` and comparison operators (build metadata ignored), `samePrecedence()` |
| `fos/plugins/manifest.hpp` | `PluginManifest`, `parseManifest()` -> `ManifestValidation`, `PluginLimits`, `ExtensionKind` (+ `isSupported`), `Compatibility`, `isCompatible()`, `checkPluginId()`, `checkRelativePath()`, `pathIdentityKey()`, `kManifestVersion` (1), `kDataPermission` (`"data"`), `kNamespaceSeparator` (`:`) |
| `fos/plugins/package.hpp` | `inspectPackage()` -> `PackageInspection` / `PluginPackage`, `resolveInside()`, `readBounded()`, `loadPackageLibraries()`, `loadPackageComponents()`, `PluginComponent`, `checkNamespacedId()` |
| `fos/plugins/manager.hpp` | `PluginManager` (`discover`, `setDisabledIds`, `setEnabled`, `plugins`, `find`, `loadInto`, `install`, `remove`), `PluginState`, `PluginRecord`, `PluginManagerOptions`, `LoadReport`, `InstallOptions`, `InstallReport` |

`tools/` holds the generator `fos_plugins_make_example` that writes the committed library of the example
plugin; it is not part of the library.

## Rules

* **Contributions.** Supported: `libraries` and `components`. `templates`, `reports`, `postprocessors` and
  `importers` are accepted with a warning and ignored (`ignoredContributions`).
* **Permissions.** Only `data` exists in this version.
* **Ids.** Plugin id: 3 to 128 characters, at least two dot-separated segments of lower-case letters, digits
  and single inner hyphens. Every contributed library entry and component id must be
  `<plugin-id>:<local-id>`; an id used twice within a plugin is an error. The directory name must equal the
  manifest id. Library entries embedded in a component are not namespaced; they are merged only when the
  user inserts the component.
* **Paths.** Relative, forward slashes, no `..`, drive letters, `:`, reserved Windows device names or
  trailing dots/spaces (identical rules on every platform). Files are resolved with symlinks followed and
  must be regular files inside the canonical plugin directory.
* **Limits** (`PluginLimits` defaults): manifest 64 KiB, library 16 MiB, component file 16 MiB, total 64
  MiB, 32 library files, 64 component files, 2000 components, 20000 entries, JSON depth 32. Sizes are
  checked before reading and the read itself is bounded.
* **States** (`PluginState`): `Invalid`, `Incompatible` (app version outside `compatibility`; the bounds
  are inclusive and a pre-release such as 0.2.0-dev is below a minimum of 0.2.0), `Shadowed`, `Disabled`,
  `Enabled`, `Loaded`, `LoadFailed`.
* **Discovery.** Search directories in order, subdirectories in byte-wise name order; names starting with
  `.` are skipped. For duplicate ids the highest version wins, equal versions the earlier search directory.
* **Loading.** `loadInto()` merges enabled plugins in id order with `ConflictPolicy::Skip` (an existing id
  in the target is kept, warning `plugins.load.skipped_existing`). Each plugin is all-or-nothing and a
  failing plugin does not affect the others. Components are returned in `LoadReport::components`, not
  merged; the application decodes them (`project::componentFromRecord`).
* **Install / remove.** `install()` validates the source fully, copies only `plugin.json`, the listed
  files and top-level `LICENSE*` / `LICENCE*` / `COPYING*` / `README*` / `NOTICE*` files through a hidden
  staging directory that is validated again, and refuses to replace a newer installed version unless
  `overwriteNewer`. `remove()` deletes only a real directory (not a symlink) directly inside `installDir`
  whose manifest id matches. Call `discover()` afterwards.

## Limitations

* Data only: no scripting, no code plugins, no contributed templates, reports, postprocessors or importers
  (ignored with a warning).
* No signature or provenance check of a package; the checks are structural and size limits.
* Plugin data is not verified against any product: a library plugin states whatever its author wrote.
