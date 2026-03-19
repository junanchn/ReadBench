# ReadBench

[English](README.md)

轻量级 Windows 文件顺序读取性能测试工具。无 CRT 依赖，约 6KB。

## 编译

```
cl /O2 /utf-8 /GS- read_files.cpp /link /nodefaultlib kernel32.lib
```

## 用法

```
read_files <目录> [.扩展名 ...]
```

不指定扩展名则读取所有文件。也可将文件夹拖放到 `read_files.bat` 上运行。

## 示例

```
> read_files C:\project .pch .obj

Scanning...
Found 115561 files
Reading...
Files:  115561
Bytes:  895551254
Time:   30416.067 ms
```
