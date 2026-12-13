# C++ Source Metrics Analyzer

A single-file C++20 command-line tool that analyses C++ source files (`.cpp`, `.h`, `.hpp`) and reports
development metrics: line counts, estimated function counts and a lexical token breakdown.
It can print results per file or in aggregate, and export them to CSV or plain text.

## Build

With any C++20 compiler:

```bash
g++ -std=c++20 -O2 src/metrics_analyzer.cpp -o metrics-analyzer
```

On Windows, open `MetricsAnalyzer.slnx` in Visual Studio 2022 (17.13 or later) and build.

## Usage

```text
metrics-analyzer [path] [options]

  path               file or folder to analyse (default: test-files)
  -r, --recursive    include subdirectories
  --per-file         print metrics for each file
  --csv <file>       export results as CSV
  --txt <file>       export results as plain text
  --no-console       suppress console output
  -h, --help         show help
```

Example:

```bash
./metrics-analyzer test-files --per-file --csv results.csv --txt results.txt
```

`test-files/` contains small sample C++ inputs.

## Author

Abinayan Krishnamoorthy
