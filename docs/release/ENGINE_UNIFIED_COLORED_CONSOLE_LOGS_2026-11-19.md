# NorthStarCpp — Unified Console Log Presentation

Date: 2026-11-19. Implemented in local development workspace.

## Format and colors

All migrated native diagnostic messages follow the same schema as the
existing MultiSink file logger:

```text
2026-11-19T03:50:14.676Z [INFO] [engine.editor.assets] [pid:15668 tid:15252] phase=index status=PASS project_records=24
2026-11-19T03:50:15.456Z [WARN] [qt] [pid:15668 tid:15252] QFont::setPointSize: Point size <= 0 (-1)
2026-11-19T03:50:16.012Z [INFO] [engine.material] [pid:15668 tid:15252] slot characters/abby/materials/abby.ymat@m00 491 ms
```

The timestamp is UTC with millisecond precision, then severity, channel,
optional pid/tid metadata, and text. Each new native diagnostic is one
physical line, including imported CR/LF and legacy literal `\\n` cases.

Color scheme:
- Timestamp: cyan.
- Channel: violet.
- TRACE: gray, DEBUG: blue, INFO: green, WARN: yellow/amber,
  ERROR: red, FATAL: white on red.
- Content: normal console foreground.

Windows VT/ANSI is enabled when available; older classic console hosts
use SetConsoleTextAttribute. Redirected stderr remains plain UTF-8 by
default. Set `FORCE_COLOR=1` or `CLICOLOR_FORCE=1` for ANSI in pipes
that explicitly support it. `NO_COLOR=1` or `CLICOLOR=0` always wins.

The .log/.ulog files always remain uncolored, machine-readable, and
compatible with the existing log reader and existing provider ABI.
The existing Console MultiSink formatter stays responsible for native
engine.logger records; no second logger provider was introduced.

## What was migrated

- StartupReport early fallback diagnostics, warnings/errors;
- AssetStore NSP mount messages;
- editor VFS session create/reuse/invalidate/refresh events;
- native model, material and animation/performance logging in viewport;
- asynchronous YDD/YDR preload;
- Qt qWarning/qCritical/qInfo/qDebug via `qInstallMessageHandler`;
- native Player runtime error paths, AI, physics, vehicle, sky and
  scripting transition diagnostic `std::fprintf(stderr, ...)` call sites;
- existing MultiSink events already have the same timestamp/level/channel
  layout and colored Console sink.

The lightweight shared header is
`engine/northstarcpp/modules/shared/console_diagnostics.hpp`.
It translates older `[PERF] [channel]` and `[WARN] [channel]` lines
to structured severity + channel. PERF maps to INFO and retains its
duration in the message rather than inventing a new ABI-level severity.

Editor and Player each register a scoped native diagnostic sink after
engine.logger initializes; they remove the sink before the logger is
destroyed. New native diagnostics are written to .log/.ulog via
engine.logger and mirrored to the terminal **only if** the logger
Console sink is disabled. This avoids duplicate copies in active Console
sink mode. Early/fallback records use the same UTC format and color
directly, without requiring the logger provider.

## Verification

1. `ninja -C out/build -j 2 northstarcpp_editor_qt`: **PASS**, rebuilt
   runtime, native viewport, Player and Qt Editor.
2. Existing Qt/V8/NSP/Editor tests: **6/6 PASS**.
3. Isolated C++/generator diagnostics tests: **7/7 PASS**.
4. `console_diagnostics_output_smoke` checks redirected timestamps,
   severity/channel/pid/tid, ANSI color when FORCE_COLOR=1, and
   NO_COLOR overriding FORCE_COLOR.
5. Actual Editor .log inspection confirms Qt warnings are serialized as
   timestamped `[WARN] [qt]` records, and V8 console events as INFO.

## Remaining boundaries

- Third-party DLLs or C libraries writing directly to stdout/stderr
  through their own logging APIs cannot be normalized without adapters.
  Do not replace process-wide Win32 console handles or wrap libc's
  stdout/stderr indiscriminately just for presentation.
- Some smoke-test and command-line reporting uses raw stdout intentionally,
  because command consumers parse exact output formats
  (e.g. Player `--inspect-providers` prints TSV).
- StartupReport emits early status to stderr and then replays it through
  engine.logger when ready. When both are independently shown in one
  terminal, the early records can be duplicated; files still keep
  the authoritative replayed record.
- QFileSystemWatcher warnings in temporary smoke-test directories are
  real Qt notifications: they are *formatted* but not suppressed.
  They require separate watcher lifecycle QA if they become noisy.

No commit/push and no replacement of production dist performed.
