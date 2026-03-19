#include <windows.h>

#pragma comment(linker, "/entry:Entry")
#pragma comment(linker, "/subsystem:console")
#pragma comment(linker, "/nodefaultlib")

// ---- 配置 ----

#define READ_CHUNK  (1024 * 1024)
#define LIST_BYTES  (16 * 1024 * 1024)
#define POOL_BYTES  (512 * 1024 * 1024)

// ---- 全局状态 ----

static HANDLE g_stdout;

static WCHAR  g_dir[32768];
static char   g_readBuf[READ_CHUNK];

struct ExtFilter {
    WCHAR list[64][32];
    int   count;
};
static ExtFilter g_filter;

struct FileList {
    WCHAR** paths;
    int     count, capacity;
    WCHAR*  pool;
    int     poolUsed, poolCapacity;
    int     skipped;
};
static FileList g_files;

static ULONGLONG g_readOk, g_readBytes, g_readFail;

// ---- 输出 ----

static void Print(const char* s) {
    DWORD n = 0;
    while (s[n]) n++;
    WriteFile(g_stdout, s, n, &n, 0);
}

static void PrintNum(ULONGLONG val) {
    char buf[21];
    int pos = 20;
    buf[pos] = 0;
    if (!val) buf[--pos] = '0';
    else while (val) { buf[--pos] = '0' + (char)(val % 10); val /= 10; }
    Print(buf + pos);
}

static void PrintMs(ULONGLONG microseconds) {
    PrintNum(microseconds / 1000);
    Print(".");
    ULONGLONG frac = microseconds % 1000;
    if (frac < 100) Print("0");
    if (frac < 10)  Print("0");
    PrintNum(frac);
    Print(" ms");
}

// ---- 工具 ----

static int StrLen(const WCHAR* s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

static WCHAR ToLower(WCHAR c) {
    return (c >= L'A' && c <= L'Z') ? c + 32 : c;
}

// ---- 扩展名过滤 ----

static void AddExtFilter(const WCHAR* ext) {
    if (g_filter.count >= 64) return;
    int n = StrLen(ext);
    if (n >= 32) return;
    int idx = g_filter.count++;
    for (int i = 0; i < n; i++)
        g_filter.list[idx][i] = ToLower(ext[i]);
    g_filter.list[idx][n] = 0;
}

static BOOL MatchExt(const WCHAR* name, int nameLen) {
    if (!g_filter.count) return TRUE;
    for (int e = 0; e < g_filter.count; e++) {
        int extLen = StrLen(g_filter.list[e]);
        if (nameLen < extLen) continue;
        BOOL match = TRUE;
        for (int i = 0; i < extLen; i++)
            if (ToLower(name[nameLen - extLen + i]) != g_filter.list[e][i])
                { match = FALSE; break; }
        if (match) return TRUE;
    }
    return FALSE;
}

// ---- 文件列表收集 ----

static void StoreFile(const WCHAR* path) {
    int n = StrLen(path);
    if (g_files.count >= g_files.capacity || g_files.poolUsed + n + 1 > g_files.poolCapacity) {
        g_files.skipped++;
        return;
    }

    WCHAR* dest = g_files.pool + g_files.poolUsed;
    for (int i = 0; i < n; i++) dest[i] = path[i];
    dest[n] = 0;

    g_files.paths[g_files.count++] = dest;
    g_files.poolUsed += n + 1;
}

static void ScanDir(WCHAR* dir, int dirLen) {
    dir[dirLen]     = L'\\';
    dir[dirLen + 1] = L'*';
    dir[dirLen + 2] = 0;

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(dir, &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        const WCHAR* name = fd.cFileName;
        if (name[0] == L'.' && (!name[1] || (name[1] == L'.' && !name[2])))
            continue;

        int nameLen = 0;
        while (name[nameLen]) nameLen++;

        int fullLen = dirLen + 1 + nameLen;
        if (fullLen >= 32760) continue;

        dir[dirLen] = L'\\';
        for (int i = 0; i < nameLen; i++)
            dir[dirLen + 1 + i] = name[i];
        dir[fullLen] = 0;

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            ScanDir(dir, fullLen);
        else if (MatchExt(name, nameLen))
            StoreFile(dir);
    } while (FindNextFileW(h, &fd));

    FindClose(h);
}

// ---- 文件读取 ----

static void ReadFile_(const WCHAR* path) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0);
    if (f == INVALID_HANDLE_VALUE) { g_readFail++; return; }

    DWORD bytesRead;
    BOOL ok = TRUE;
    for (;;) {
        if (!ReadFile(f, g_readBuf, READ_CHUNK, &bytesRead, 0)) { ok = FALSE; break; }
        if (!bytesRead) break;
        g_readBytes += bytesRead;
    }
    CloseHandle(f);

    if (ok) g_readOk++; else g_readFail++;
}

// ---- 命令行解析 ----

static WCHAR* SkipSpaces(WCHAR* p) {
    while (*p == L' ' || *p == L'\t') p++;
    return p;
}

static WCHAR* NextToken(WCHAR* p, WCHAR** out) {
    if (*p == L'"') {
        *out = ++p;
        while (*p && *p != L'"') p++;
    } else {
        *out = p;
        while (*p && *p != L' ' && *p != L'\t') p++;
    }
    if (*p) *p++ = 0;
    return SkipSpaces(p);
}

static WCHAR* SkipExeName(WCHAR* cmd) {
    if (*cmd == L'"') {
        cmd++;
        while (*cmd && *cmd != L'"') cmd++;
        if (*cmd) cmd++;
    } else {
        while (*cmd && *cmd != L' ' && *cmd != L'\t') cmd++;
    }
    return SkipSpaces(cmd);
}

// ---- 入口 ----

extern "C" void Entry() {
    g_stdout = GetStdHandle(STD_OUTPUT_HANDLE);

    WCHAR* args = SkipExeName(GetCommandLineW());
    if (!*args) {
        Print("Usage: read_files <dir> [.ext ...]\r\n");
        Print("  No ext filter = read all files\r\n");
        ExitProcess(1);
    }

    WCHAR* dirArg;
    args = NextToken(args, &dirArg);

    int dirLen = 0;
    while (dirArg[dirLen]) { g_dir[dirLen] = dirArg[dirLen]; dirLen++; }
    while (dirLen > 0 && g_dir[dirLen - 1] == L'\\') dirLen--;
    g_dir[dirLen] = 0;

    while (*args) {
        WCHAR* ext;
        args = NextToken(args, &ext);
        if (*ext) AddExtFilter(ext);
    }

    g_files.capacity     = LIST_BYTES / sizeof(WCHAR*);
    g_files.poolCapacity = POOL_BYTES / sizeof(WCHAR);
    g_files.paths = (WCHAR**)VirtualAlloc(0, LIST_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    g_files.pool  = (WCHAR*) VirtualAlloc(0, POOL_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!g_files.paths || !g_files.pool) {
        Print("Out of memory\r\n");
        ExitProcess(1);
    }

    Print("Scanning...\r\n");
    ScanDir(g_dir, dirLen);
    Print("Found "); PrintNum((ULONGLONG)g_files.count); Print(" files\r\n");
    if (g_files.skipped) {
        Print("WARNING: "); PrintNum((ULONGLONG)g_files.skipped);
        Print(" files skipped (list/pool full)\r\n");
    }

    Print("Reading...\r\n");
    LARGE_INTEGER t0, t1, freq;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    for (int i = 0; i < g_files.count; i++)
        ReadFile_(g_files.paths[i]);

    QueryPerformanceCounter(&t1);
    ULONGLONG us = (t1.QuadPart - t0.QuadPart) * 1000000 / freq.QuadPart;

    Print("Files:  "); PrintNum(g_readOk);    Print("\r\n");
    Print("Bytes:  "); PrintNum(g_readBytes); Print("\r\n");
    Print("Time:   "); PrintMs(us);           Print("\r\n");
    if (g_readFail) {
        Print("Failed: "); PrintNum(g_readFail); Print("\r\n");
    }

    ExitProcess(0);
}
