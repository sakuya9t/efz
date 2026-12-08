// The mod's log: mods\CpuCombo\CpuCombo.log, written afresh each run, a line each with
// the time since the game started and a topic.
#ifndef CPUCOMBO_LOG_H
#define CPUCOMBO_LOG_H

namespace cpucombo {

// Opens the log at `path` (UTF-16); no log if it can't be written.
void OpenLog(const wchar_t* path);
void CloseLog();

#if defined(__GNUC__)
#define CPUCOMBO_PRINTF(a, b) __attribute__((format(printf, a, b)))
#else
#define CPUCOMBO_PRINTF(a, b)
#endif

void LogInfo(const char* topic, const char* format, ...) CPUCOMBO_PRINTF(2, 3);
void LogWarn(const char* topic, const char* format, ...) CPUCOMBO_PRINTF(2, 3);

} // namespace cpucombo

#endif
