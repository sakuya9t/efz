#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <windows.h>

namespace cpucombo {

namespace {

FILE* g_log = nullptr;
DWORD g_start = 0;

void Line(const char* level, const char* topic, const char* format, va_list args)
{
    if (!g_log)
        return;
    DWORD ms = GetTickCount() - g_start;
    fprintf(g_log, "%7lu.%03lu %s %s: ", (unsigned long)(ms / 1000), (unsigned long)(ms % 1000),
            level, topic);
    vfprintf(g_log, format, args);
    fputc('\n', g_log);
    fflush(g_log);
}

} // namespace

void OpenLog(const wchar_t* path)
{
    CloseLog();
    g_start = GetTickCount();
    g_log = _wfopen(path, L"w");
}

void CloseLog()
{
    if (g_log)
        fclose(g_log);
    g_log = nullptr;
}

void LogInfo(const char* topic, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    Line("info", topic, format, args);
    va_end(args);
}

void LogWarn(const char* topic, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    Line("warn", topic, format, args);
    va_end(args);
}

} // namespace cpucombo
