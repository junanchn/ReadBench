# ReadBench

[中文版](README.zh-CN.md)

Lightweight Windows tool for benchmarking sequential file read performance. No CRT dependency, ~6KB binary.

## Build

```
cl /O2 /utf-8 /GS- read_files.cpp /link /nodefaultlib kernel32.lib
```

## Usage

```
read_files <dir> [.ext ...]
```

No extensions = read all files. Drag a folder onto `read_files.bat` for interactive use.

## Example

```
> read_files C:\project .pch .obj

Scanning...
Found 115561 files
Reading...
Files:  115561
Bytes:  895551254
Time:   30416.067 ms
```
