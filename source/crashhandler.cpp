/*****************************************************************************
 * Crash reporting for the x265 CLI (Mod by Rafmib)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * The report code runs while the process is broken: it avoids the C runtime
 * (no stdio, no malloc, no locale) and formats its text by hand.
 *****************************************************************************/

#include "crashhandler.h"
#include "x265.h"

#include <stdlib.h>
#include <string.h>
#include <signal.h>

#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#else
#include <unistd.h>
#include <fcntl.h>
#if defined(__APPLE__) || defined(__GLIBC__)
#include <execinfo.h>
#define X265_CRASH_BACKTRACE 1
#endif
#endif

namespace {

const size_t CRASH_PATH_SIZE = 4096;
const int CRASH_STACK_FRAMES = 16;

char g_logfn[CRASH_PATH_SIZE];
char g_inputfn[CRASH_PATH_SIZE];
char g_outputfn[CRASH_PATH_SIZE];
volatile uint32_t g_frame;
volatile uint32_t g_total;
volatile bool g_haveFrame;

/* Test hook, inert unless the environment variable X265_CRASH_TEST is set to
 * "<kind>@<frame>", kind being segv, abort, stack or throw. */
int g_testKind;
uint32_t g_testFrame;
volatile int g_zero;

/* ---- text building without the C runtime ---- */

struct Text
{
    char   buf[2048];
    size_t len;

    Text() : len(0) { buf[0] = 0; }

    Text& str(const char* s)
    {
        while (s && *s && len + 1 < sizeof(buf))
            buf[len++] = *s++;
        buf[len] = 0;
        return *this;
    }

    Text& dec(uint64_t v)
    {
        char t[24];
        int n = 0;
        do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (n && len + 1 < sizeof(buf))
            buf[len++] = t[--n];
        buf[len] = 0;
        return *this;
    }

    Text& hex(uint64_t v, int minDigits)
    {
        static const char digits[] = "0123456789ABCDEF";
        str("0x");
        bool started = false;
        for (int i = 15; i >= 0; i--)
        {
            int d = (int)((v >> (i * 4)) & 0xF);
            if (d || started || i < minDigits)
            {
                started = true;
                if (len + 1 < sizeof(buf))
                    buf[len++] = digits[d];
            }
        }
        buf[len] = 0;
        return *this;
    }
};

const char* const PREFIX = "x265 [FLAW]: crash: ";

void addProgress(Text& t)
{
    if (!g_haveFrame)
    {
        t.str("no frame encoded yet");
        return;
    }
    t.str("frames encoded so far: ").dec(g_frame);
    if (g_total)
        t.str("/").dec(g_total);
}

void setTestHook()
{
    const char* v = getenv("X265_CRASH_TEST");
    if (!v || !*v)
        return;
    const char* at = strchr(v, '@');
    size_t kindLen = at ? (size_t)(at - v) : strlen(v);
    static const char* const kinds[] = { "segv", "abort", "stack", "throw" };
    for (int i = 0; i < 4; i++)
        if (strlen(kinds[i]) == kindLen && !strncmp(v, kinds[i], kindLen))
            g_testKind = i + 1;
    g_testFrame = at ? (uint32_t)strtoul(at + 1, NULL, 10) : 1;
    if (!g_testFrame)
        g_testFrame = 1;
}

void copyPath(char* dst, const char* src)
{
    if (src && *src)
    {
        size_t n = strlen(src);
        if (n >= CRASH_PATH_SIZE)
            n = CRASH_PATH_SIZE - 1;
        memcpy(dst, src, n);
        dst[n] = 0;
    }
}

#if defined(_MSC_VER)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
int recurseForever(int depth)
{
    volatile char pad[4096];
    pad[0] = (char)depth;
    pad[4095] = pad[0];
    if (g_zero == 0)
        return recurseForever(depth + 1) + pad[4095];
    return pad[4095];
}

void runTestHook()
{
    switch (g_testKind)
    {
    case 1: *(volatile int*)(uintptr_t)g_zero = 1; break;
    case 2: abort(); break;
    case 3: recurseForever(0); break;
    case 4:
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
        throw 42;
#else
        abort(); /* built with -fno-exceptions: an uncaught throw ends in abort() anyway */
#endif
    default: break;
    }
}

#ifdef _WIN32

/* ---- Windows ---- */

typedef BOOL (WINAPI *MiniDumpWriteDumpFn)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                                           PMINIDUMP_EXCEPTION_INFORMATION,
                                           PMINIDUMP_USER_STREAM_INFORMATION,
                                           PMINIDUMP_CALLBACK_INFORMATION);

MiniDumpWriteDumpFn g_miniDumpWriteDump;
volatile LONG g_entered;

const DWORD CRASH_CODE_ABORT = 0x40000015;       /* STATUS_FATAL_APP_EXIT */
const DWORD CRASH_CODE_INVALID_PARAM = 0xC000000D;

struct CrashJob
{
    EXCEPTION_POINTERS* ep;
    DWORD               threadId;
};

void writeHandle(HANDLE h, const char* s, size_t len, bool console)
{
    if (h == INVALID_HANDLE_VALUE || !h || !len)
        return;
    DWORD written;
    if (console)
    {
        wchar_t w[2048];
        int n = MultiByteToWideChar(CP_UTF8, 0, s, (int)len, w, 2048);
        if (n > 0)
            WriteConsoleW(h, w, (DWORD)n, &written, NULL);
    }
    else
        WriteFile(h, s, (DWORD)len, &written, NULL);
}

bool isRealFile(const char* path)
{
    return path && *path && strcmp(path, "-") && _stricmp(path, "NUL") && strcmp(path, "/dev/null") &&
           strncmp(path, "\\.\\", 4);
}

/* Creates <base><suffix>, overwriting it. */
HANDLE createBeside(const char* base, const wchar_t* suffix, wchar_t* pathOut)
{
    if (!isRealFile(base))
        return INVALID_HANDLE_VALUE;
    int n = MultiByteToWideChar(CP_UTF8, 0, base, -1, pathOut, (int)CRASH_PATH_SIZE);
    size_t suffixLen = wcslen(suffix);
    if (n <= 0 || (size_t)n + suffixLen > CRASH_PATH_SIZE)
        return INVALID_HANDLE_VALUE;
    memcpy(pathOut + n - 1, suffix, (suffixLen + 1) * sizeof(wchar_t));
    return CreateFileW(pathOut, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

/* Creates a crash file next to the log file (when asked), else next to the
 * source (input) file, else next to the output file, else in %TEMP%. */
HANDLE createCrashFile(const wchar_t* suffix, bool besideLog, wchar_t* pathOut)
{
    HANDLE f = besideLog ? createBeside(g_logfn, suffix, pathOut) : INVALID_HANDLE_VALUE;
    if (f == INVALID_HANDLE_VALUE)
        f = createBeside(g_inputfn, suffix, pathOut);
    if (f == INVALID_HANDLE_VALUE)
        f = createBeside(g_outputfn, suffix, pathOut);
    if (f == INVALID_HANDLE_VALUE)
    {
        wchar_t temp[MAX_PATH + 1];
        DWORD n = GetTempPathW(MAX_PATH + 1, temp);
        char base[MAX_PATH * 3 + 64];
        if (n && n <= MAX_PATH && WideCharToMultiByte(CP_UTF8, 0, temp, -1, base, MAX_PATH * 3, NULL, NULL))
        {
            Text b;
            b.str(base).str("x265-crash-").dec(GetCurrentProcessId());
            f = createBeside(b.buf, suffix, pathOut);
        }
    }
    return f;
}

/* Full path of a file, as UTF-8. */
void fullPathUtf8(const wchar_t* path, char* out, size_t outSize)
{
    wchar_t full[CRASH_PATH_SIZE];
    DWORD fullLen = GetFullPathNameW(path, CRASH_PATH_SIZE, full, NULL);
    const wchar_t* shown = fullLen && fullLen < CRASH_PATH_SIZE ? full : path;
    if (!WideCharToMultiByte(CP_UTF8, 0, shown, -1, out, (int)outSize, NULL, NULL))
        out[0] = 0;
}

char g_cmdline[32768 * 3];

struct Sinks
{
    HANDLE  err;
    bool    errConsole;
    HANDLE  log;
    bool    ownLog;     /* log created for this crash, no --log-file */
    wchar_t ownLogPath[CRASH_PATH_SIZE];

    Sinks() : err(GetStdHandle(STD_ERROR_HANDLE)), errConsole(false), log(INVALID_HANDLE_VALUE), ownLog(false)
    {
        DWORD mode;
        errConsole = err && err != INVALID_HANDLE_VALUE && GetConsoleMode(err, &mode);
        ownLogPath[0] = 0;
        if (g_logfn[0])
        {
            wchar_t w[CRASH_PATH_SIZE];
            if (MultiByteToWideChar(CP_UTF8, 0, g_logfn, -1, w, (int)CRASH_PATH_SIZE))
                log = CreateFileW(w, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                  OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        }
        if (log == INVALID_HANDLE_VALUE)
        {
            log = createCrashFile(L".crash.log", false, ownLogPath);
            ownLog = log != INVALID_HANDLE_VALUE;
            if (ownLog)
            {
                /* this file stands alone: say what was running */
                DWORD written;
                const wchar_t* cmd = GetCommandLineW();
                int n = cmd ? WideCharToMultiByte(CP_UTF8, 0, cmd, -1, g_cmdline, (int)sizeof(g_cmdline), NULL, NULL) : 0;
                Text head;
                head.str(PREFIX).str("command line: ");
                WriteFile(log, head.buf, (DWORD)head.len, &written, NULL);
                if (n > 1)
                    WriteFile(log, g_cmdline, (DWORD)(n - 1), &written, NULL);
                WriteFile(log, "\n", 1, &written, NULL);
            }
        }
    }

    ~Sinks()
    {
        if (log != INVALID_HANDLE_VALUE)
            CloseHandle(log);
    }

    void line(const Text& t)
    {
        Text out;
        out.str(PREFIX).str(t.buf).str("\n");
        writeHandle(err, out.buf, out.len, errConsole);
        writeHandle(log, out.buf, out.len, false);
    }

    void stderrLine(const Text& t)
    {
        Text out;
        out.str(PREFIX).str(t.buf).str("\n");
        writeHandle(err, out.buf, out.len, errConsole);
    }
};

const char* exceptionName(DWORD code)
{
    switch (code)
    {
    case EXCEPTION_ACCESS_VIOLATION:         return "access violation";
    case EXCEPTION_IN_PAGE_ERROR:            return "in-page error (I/O error on a mapped file or the page file)";
    case EXCEPTION_ILLEGAL_INSTRUCTION:      return "illegal instruction (CPU lacks an instruction set this build uses?)";
    case EXCEPTION_PRIV_INSTRUCTION:         return "privileged instruction";
    case EXCEPTION_STACK_OVERFLOW:           return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:       return "integer divide by zero";
    case EXCEPTION_INT_OVERFLOW:             return "integer overflow";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:       return "floating-point divide by zero";
    case EXCEPTION_FLT_INVALID_OPERATION:    return "floating-point invalid operation";
    case EXCEPTION_FLT_OVERFLOW:             return "floating-point overflow";
    case EXCEPTION_DATATYPE_MISALIGNMENT:    return "misaligned data access";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:    return "array bounds exceeded";
    case EXCEPTION_BREAKPOINT:               return "breakpoint";
    case 0xC0000374:                         return "heap corruption";
    case 0xC0000409:                         return "stack buffer overrun or fail-fast";
    case 0xC0000017:                         return "out of memory";
    case 0xE06D7363:                         return "uncaught C++ exception";
    case CRASH_CODE_ABORT:                   return "abort() called (uncaught C++ exception, failed allocation or internal check)";
    case CRASH_CODE_INVALID_PARAM:           return "invalid parameter passed to a C runtime function";
    default:                                 return "unknown exception";
    }
}

/* Writes "module+0xoffset"; returns false when the address is in no module. */
bool addModule(Text& t, uint64_t addr)
{
    HMODULE m = NULL;
    if (addr && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   (LPCWSTR)(uintptr_t)addr, &m) && m)
    {
        wchar_t w[MAX_PATH];
        DWORD n = GetModuleFileNameW(m, w, MAX_PATH);
        if (n && n < MAX_PATH)
        {
            const wchar_t* base = w;
            for (const wchar_t* p = w; *p; p++)
                if (*p == L'\\' || *p == L'/')
                    base = p + 1;
            char u[MAX_PATH * 3];
            if (WideCharToMultiByte(CP_UTF8, 0, base, -1, u, (int)sizeof(u), NULL, NULL))
            {
                t.str(u).str("+").hex(addr - (uintptr_t)m, 1);
                return true;
            }
        }
    }
    t.str("?").str(" (").hex(addr, 16).str(")");
    return false;
}

#if defined(_MSC_VER) && defined(_M_X64)
/* Unwinds the crashing thread with the x64 unwind tables. Frames are given as
 * module+offset: resolve them with the matching PDB. Assembly primitives carry
 * no unwind data, so past one of them the walk stops early. */
int walkStack(const CONTEXT* start, uint64_t* frames, int maxFrames)
{
    int n = 0;
    __try
    {
        CONTEXT ctx = *start;
        while (n < maxFrames && ctx.Rip)
        {
            frames[n++] = ctx.Rip;
            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &imageBase, NULL);
            if (fn)
            {
                PVOID handlerData;
                DWORD64 establisher;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, fn, &ctx, &handlerData, &establisher, NULL);
            }
            else
            {
                /* leaf function, or code without unwind data */
                ctx.Rip = *(DWORD64*)ctx.Rsp;
                ctx.Rsp += 8;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    return n;
}
#endif

void writeDump(Sinks& sinks, const CrashJob& job)
{
    Text t;
    if (!g_miniDumpWriteDump)
    {
        sinks.line(t.str("minidump not written: dbghelp.dll unavailable"));
        return;
    }

    wchar_t path[CRASH_PATH_SIZE];
    HANDLE f = createCrashFile(L".crash.dmp", true, path);
    if (f == INVALID_HANDLE_VALUE)
    {
        sinks.line(t.str("minidump not written: no writable location (error ").dec(GetLastError()).str(")"));
        return;
    }

    MINIDUMP_EXCEPTION_INFORMATION mei;
    mei.ThreadId = job.threadId;
    mei.ExceptionPointers = job.ep;
    mei.ClientPointers = FALSE;
    MINIDUMP_TYPE type = (MINIDUMP_TYPE)(MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules |
                                         MiniDumpWithIndirectlyReferencedMemory);
    BOOL ok = g_miniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f, type, &mei, NULL, NULL);
    DWORD err = ok ? 0 : GetLastError();
    CloseHandle(f);

    char u[CRASH_PATH_SIZE * 3];
    fullPathUtf8(path, u, sizeof(u));
    if (ok)
        sinks.line(t.str("minidump written to ").str(u));
    else
    {
        DeleteFileW(path);
        sinks.line(t.str("minidump failed (error ").hex(err, 1).str("): ").str(u));
    }
}

DWORD WINAPI reportThread(LPVOID arg)
{
    const CrashJob& job = *(const CrashJob*)arg;
    const EXCEPTION_RECORD* rec = job.ep->ExceptionRecord;
    Sinks sinks;

    /* end the progress line, which finishes with \r */
    writeHandle(sinks.err, "\n", 1, sinks.errConsole);

    Text t;
    t.str("unhandled exception ").hex(rec->ExceptionCode, 8).str(" (").str(exceptionName(rec->ExceptionCode));
    if ((rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || rec->ExceptionCode == EXCEPTION_IN_PAGE_ERROR) &&
        rec->NumberParameters >= 2)
    {
        ULONG_PTR op = rec->ExceptionInformation[0];
        t.str(op == 0 ? ", reading " : op == 1 ? ", writing " : op == 8 ? ", executing " : ", at ");
        t.hex(rec->ExceptionInformation[1], 1);
    }
    if (rec->ExceptionCode == EXCEPTION_IN_PAGE_ERROR && rec->NumberParameters >= 3)
        t.str(", status ").hex(rec->ExceptionInformation[2], 8);
    t.str(")");
    sinks.line(t);

    Text where;
    where.str("at ");
    addModule(where, (uint64_t)(uintptr_t)rec->ExceptionAddress);
    where.str(", thread ").dec(job.threadId);
    sinks.line(where);

    Text prog;
    addProgress(prog);
    sinks.line(prog);

    Text ver;
    ver.str("x265 ").str(x265_version_str).str(" [").str(x265_build_info_str).str("]");
    sinks.line(ver);

#if defined(_MSC_VER) && defined(_M_X64)
    uint64_t frames[CRASH_STACK_FRAMES];
    int n = walkStack(job.ep->ContextRecord, frames, CRASH_STACK_FRAMES);
    for (int i = 0; i < n; i++)
    {
        Text f;
        f.str("  #").dec(i).str(" ");
        if (!addModule(f, frames[i]) && i)
            break;
        sinks.line(f);
    }
#endif

    writeDump(sinks, job);

    if (sinks.ownLog)
    {
        char u[CRASH_PATH_SIZE * 3];
        fullPathUtf8(sinks.ownLogPath, u, sizeof(u));
        Text where2;
        sinks.stderrLine(where2.str("report written to ").str(u));
    }
    return 0;
}

void report(EXCEPTION_POINTERS* ep)
{
    if (InterlockedExchange(&g_entered, 1))
    {
        /* another thread is already reporting; the process ends when it is done */
        Sleep(90000);
        return;
    }
    CrashJob job = { ep, GetCurrentThreadId() };
    /* report from a fresh thread: the crashing one may have no stack left */
    HANDLE th = CreateThread(NULL, 256 * 1024, reportThread, &job, 0, NULL);
    if (th)
    {
        WaitForSingleObject(th, 60000);
        CloseHandle(th);
    }
    else
        reportThread(&job);
}

LONG WINAPI unhandledFilter(EXCEPTION_POINTERS* ep)
{
    report(ep);
    /* let Windows go on as before: event log entry, WER, exit code = exception code */
    return EXCEPTION_CONTINUE_SEARCH;
}

void reportWithoutException(DWORD code)
{
    CONTEXT ctx;
    memset(&ctx, 0, sizeof(ctx));
    RtlCaptureContext(&ctx);
    EXCEPTION_RECORD rec;
    memset(&rec, 0, sizeof(rec));
    rec.ExceptionCode = code;
#if defined(_M_X64)
    rec.ExceptionAddress = (PVOID)(uintptr_t)ctx.Rip;
#elif defined(_M_ARM64)
    rec.ExceptionAddress = (PVOID)(uintptr_t)ctx.Pc;
#elif defined(_M_IX86)
    rec.ExceptionAddress = (PVOID)(uintptr_t)ctx.Eip;
#endif
    EXCEPTION_POINTERS ep = { &rec, &ctx };
    report(&ep);
}

void abortHandler(int)
{
    reportWithoutException(CRASH_CODE_ABORT);
    /* returning lets abort() end the process */
}

#if defined(_MSC_VER) || defined(_UCRT)
void invalidParameterHandler(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
{
    reportWithoutException(CRASH_CODE_INVALID_PARAM);
    TerminateProcess(GetCurrentProcess(), CRASH_CODE_INVALID_PARAM);
}
#endif

void installPlatform(int, char**)
{
    HMODULE dbghelp = LoadLibraryExW(L"dbghelp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (dbghelp)
        g_miniDumpWriteDump = (MiniDumpWriteDumpFn)(void*)GetProcAddress(dbghelp, "MiniDumpWriteDump");
    SetUnhandledExceptionFilter(unhandledFilter);
    signal(SIGABRT, abortHandler);
#if defined(_MSC_VER) || defined(_UCRT)
    _set_invalid_parameter_handler(invalidParameterHandler);
#endif
}

#else

/* ---- POSIX (macOS, Linux) ---- */

volatile int g_entered;
char g_altStack[64 * 1024];
int g_argc;
char** g_argv;
char g_tmpdir[CRASH_PATH_SIZE];

void writeFd(int fd, const char* s, size_t len)
{
    while (fd >= 0 && len)
    {
        ssize_t w = write(fd, s, len);
        if (w <= 0)
            return;
        s += w;
        len -= (size_t)w;
    }
}

bool isRealFile(const char* path)
{
    return path && *path && strcmp(path, "-") && strcmp(path, "/dev/null");
}

/* Creates <base><suffix>, overwriting it. */
int createBeside(const char* base, const char* suffix, char* pathOut)
{
    if (!isRealFile(base))
        return -1;
    size_t a = strlen(base), b = strlen(suffix);
    if (a + b + 1 > CRASH_PATH_SIZE)
        return -1;
    memcpy(pathOut, base, a);
    memcpy(pathOut + a, suffix, b + 1);
    return open(pathOut, O_WRONLY | O_CREAT | O_TRUNC, 0644);
}

/* Creates a crash file next to the source (input) file, else next to the
 * output file, else in $TMPDIR. */
int createCrashFile(const char* suffix, char* pathOut)
{
    int fd = createBeside(g_inputfn, suffix, pathOut);
    if (fd < 0)
        fd = createBeside(g_outputfn, suffix, pathOut);
    if (fd < 0)
    {
        Text b;
        b.str(g_tmpdir).str("/x265-crash-").dec((uint64_t)getpid());
        fd = createBeside(b.buf, suffix, pathOut);
    }
    return fd;
}

const char* signalName(int sig)
{
    switch (sig)
    {
    case SIGSEGV: return "SIGSEGV, invalid memory access";
    case SIGBUS:  return "SIGBUS, bus error";
    case SIGILL:  return "SIGILL, illegal instruction (CPU lacks an instruction set this build uses?)";
    case SIGFPE:  return "SIGFPE, arithmetic error";
    case SIGABRT: return "SIGABRT, abort() called (uncaught C++ exception, failed allocation or internal check)";
    default:      return "unknown signal";
    }
}

void posixHandler(int sig, siginfo_t* si, void*)
{
    if (__sync_lock_test_and_set(&g_entered, 1))
    {
        /* another thread is already reporting */
        sleep(60);
        signal(sig, SIG_DFL);
        raise(sig);
        return;
    }

    int logFd = g_logfn[0] ? open(g_logfn, O_WRONLY | O_APPEND | O_CREAT, 0644) : -1;
    static char ownLogPath[CRASH_PATH_SIZE];
    bool ownLog = false;
    if (logFd < 0)
    {
        logFd = createCrashFile(".crash.log", ownLogPath);
        ownLog = logFd >= 0;
        if (ownLog)
        {
            /* this file stands alone: say what was running */
            writeFd(logFd, PREFIX, strlen(PREFIX));
            writeFd(logFd, "command line:", 13);
            for (int i = 0; i < g_argc && g_argv && g_argv[i]; i++)
            {
                writeFd(logFd, " ", 1);
                writeFd(logFd, g_argv[i], strlen(g_argv[i]));
            }
            writeFd(logFd, "\n", 1);
        }
    }
    writeFd(2, "\n", 1);

    Text lines[4];
    lines[0].str("signal ").dec((uint64_t)sig).str(" (").str(signalName(sig)).str(")");
    if (si && (sig == SIGSEGV || sig == SIGBUS || sig == SIGILL || sig == SIGFPE))
        lines[0].str(", address ").hex((uint64_t)(uintptr_t)si->si_addr, 1);
    addProgress(lines[1]);
    lines[2].str("x265 ").str(x265_version_str).str(" [").str(x265_build_info_str).str("]");
#if defined(__APPLE__)
    lines[3].str("system crash report: ~/Library/Logs/DiagnosticReports");
#endif
    for (int i = 0; i < 4; i++)
    {
        if (!lines[i].len)
            continue;
        Text out;
        out.str(PREFIX).str(lines[i].buf).str("\n");
        writeFd(2, out.buf, out.len);
        writeFd(logFd, out.buf, out.len);
    }

#if X265_CRASH_BACKTRACE
    void* frames[CRASH_STACK_FRAMES + 2];
    int n = backtrace(frames, CRASH_STACK_FRAMES + 2);
    Text head;
    head.str(PREFIX).str("stack:\n");
    writeFd(2, head.buf, head.len);
    backtrace_symbols_fd(frames, n, 2);
    if (logFd >= 0)
    {
        writeFd(logFd, head.buf, head.len);
        backtrace_symbols_fd(frames, n, logFd);
    }
#endif

    if (logFd >= 0)
        close(logFd);
    if (ownLog)
    {
        Text where;
        where.str(PREFIX).str("report written to ").str(ownLogPath).str("\n");
        writeFd(2, where.buf, where.len);
    }

    /* default action: the process ends with the same signal */
    signal(sig, SIG_DFL);
    raise(sig);
}

void installPlatform(int argc, char** argv)
{
    g_argc = argc;
    g_argv = argv;
    const char* tmp = getenv("TMPDIR");
    copyPath(g_tmpdir, tmp && *tmp ? tmp : "/tmp");
    size_t n = strlen(g_tmpdir);
    if (n > 1 && g_tmpdir[n - 1] == '/')
        g_tmpdir[n - 1] = 0;
#if X265_CRASH_BACKTRACE
    /* the first call may load libraries: do it now, not in the handler */
    void* warm[2];
    backtrace(warm, 2);
#endif
    /* The alternate stack serves only the main thread: a stack overflow in
     * an encoder thread ends the process without a report. */
    stack_t ss;
    memset(&ss, 0, sizeof(ss));
    ss.ss_sp = g_altStack;
    ss.ss_size = sizeof(g_altStack);
    sigaltstack(&ss, NULL);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = posixHandler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    const int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
    for (size_t i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++)
        sigaction(sigs[i], &sa, NULL);
}

#endif

} // namespace

void crashHandlerInstall(int argc, char** argv)
{
    setTestHook();
    installPlatform(argc, argv);
}

void crashHandlerSetFiles(const char* logfn, const char* inputfn, const char* outputfn)
{
    if (!g_logfn[0])
        copyPath(g_logfn, logfn);
    if (!g_inputfn[0])
        copyPath(g_inputfn, inputfn);
    if (!g_outputfn[0])
        copyPath(g_outputfn, outputfn);
}

void crashHandlerNoteFrame(uint32_t frameNum, uint32_t totalFrames)
{
    g_frame = frameNum;
    g_total = totalFrames;
    g_haveFrame = true;
    if (g_testKind && frameNum >= g_testFrame)
        runTestHook();
}
