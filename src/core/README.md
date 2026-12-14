<!-- SPDX-License-Identifier: AGPL-3.0-only -->
# fos::core — result, diagnostics, units, ids, log

Base types shared by every other module. No dependencies (no Qt, no third-party libraries).
Expected failures are returned as `core::Result` (exceptions are reserved for programming errors and
out-of-memory). Lengths are millimetres and angles degrees (ADR-0003); rounding happens only for display
and export.

| Header | Contents |
|---|---|
| `fos/core/result.hpp` | `Result<T>` / `Result<void>` (C++20 stand-in for `std::expected`: `ok()`, `value()`, `error()`, `valueOr()`), `Error{code, message, context}`, `ErrorCode` (`InvalidArgument`, `NotFound`, `AlreadyExists`, `ParseError`, `CyclicDependency`, `ConstraintViolation`, `IoError`, `CorruptData`, `UnsupportedVersion`, `Unsupported`, `Cancelled`, `Internal`), `makeError()`, `toString(ErrorCode)` |
| `fos/core/diagnostic.hpp` | `Severity` (`Info`, `Warning`, `Error`), `Diagnostic{severity, code, message, entityId}` (stable machine-readable code plus an English sentence), `Diagnostics`, `hasErrors()` |
| `fos/core/units.hpp` | `kLengthEps` (1e-6 mm), `kMmPerInch`, `kPi`, `kDisplayDecimals`; conversions (`inchesToMm`, `mmToInches`, `cmToMm`, `mToMm`, `mmToM`, `degToRad`, `radToDeg`); `approxEqual`, `approxZero`, `definitelyLess`, `definitelyGreater`; `roundTo()` (half away from zero) and `formatLength()` (locale independent, no trailing zeros, never `-0`) |
| `fos/core/id.hpp` | `TypedId<Tag>` (strongly typed string id with ordering and `std::hash`), `newUuid()` (random RFC 4122 v4, lower case), `newId<Tag>()` |
| `fos/core/log.hpp` | `LogLevel`, `LogSink`, `setLogSink()` (default: stderr, nullptr restores it), `setLogLevel()`, `log()` and `logDebug` / `logInfo` / `logWarning` / `logError` |

## Conventions

* **Ids.** User-created entities get a random UUID; entities generated from a parametric definition get a
  deterministic path-like id (`<owner-id>/side.left`) so that they keep their identity across
  recalculation, save and reload.
* **Diagnostics.** Messages are specific and actionable; codes are stable (for example
  `machining.hole.too_deep`).
* **Tolerance.** `kLengthEps` is the default distance below which two lengths are equal.

## Limitations

* `Result` is a minimal type: no monadic operations; `value()` is checked only by `assert`.
* The log sink is process-wide.
