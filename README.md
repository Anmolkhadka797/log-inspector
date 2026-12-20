# Log Inspector

[![CI](https://github.com/Anmolkhadka797/log-inspector/actions/workflows/ci.yml/badge.svg)](https://github.com/Anmolkhadka797/log-inspector/actions/workflows/ci.yml)

A small C command-line utility for summarizing structured application logs on UNIX-like systems. It reads logs from a file or standard input and reports counts by severity and service, with filters for incident investigations and JSON output for automation.

## Build

Requires a C11 compiler, POSIX command-line environment, and Make (Linux or macOS).

```bash
make
./log-inspector --help
```

## Input format

Each line uses a UTC timestamp, severity, service name, and a message:

```text
2026-10-01T09:02:03Z WARN database Slow query detected
2026-10-01T09:05:00Z ERROR api Request failed
```

Levels are `DEBUG`, `INFO`, `WARN`, `ERROR`, and `CRITICAL`. Service names use letters, digits, dots, dashes or underscores. The sample file contains fictional application events.

## Examples

```bash
# Summarize the included sample
./log-inspector examples/sample.log

# Review warnings and more severe events for a specific service
./log-inspector --min-level WARN --service database examples/sample.log

# Time-based filtering and JSON output (UTC)
./log-inspector --since 2026-10-01T09:05:00Z --json examples/sample.log

# Work in a UNIX pipeline
cat examples/sample.log | ./log-inspector --min-level ERROR --json
```

Example output:

```text
LOG SUMMARY
Lines read: 7
Malformed:  0
Matched:    7

BY LEVEL
DEBUG    1
INFO     3
WARN     1
ERROR    1
CRITICAL 1

BY SERVICE
api                      3
database                 3
worker                   1
```

## Options

| Option | Description |
| --- | --- |
| `--min-level LEVEL` | Match this severity or higher |
| `--service NAME` | Match an exact service name |
| `--since UTC_TIMESTAMP` | Match events at or after the given timestamp |
| `--json` | Emit structured JSON instead of a text summary |
| `--strict` | Return exit code 2 if malformed records were encountered |
| `FILE` or `-` | Read a file or standard input (default: standard input) |

The report includes all input-line and malformed-line counts; severity and service counts include matching valid records only. Records are processed in input order, service totals are sorted by count with alphabetical tie-breaking, and message text is not included in the output.

## Verify

```bash
make test
```

The test suite drives the compiled program, exercising parsing, combined filters, malformed timestamps, oversized records, embedded NUL bytes, JSON structure, pipelines, and exit codes. CI compiles with strict warnings on Linux and macOS.

## Design and limitations

The program streams the input using POSIX `getline`, validates fixed-width UTC timestamps before comparing them, and summarizes service counts using a dynamically allocated table. It rejects malformed records and records over 64 KiB, although `getline` may allocate memory for the full line before that limit is checked. Memory for service counts grows with distinct matching services. It does not parse arbitrary syslog formats, time zones, leap seconds, or multiline messages.

Exit codes: 0 for success, 1 for argument, allocation, or I/O errors, and 2 for malformed input under `--strict`. Avoid placing sensitive logs in this repository; local log files are ignored by Git except for the fictional sample.
