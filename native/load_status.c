#include "load_status.h"
#include <stdio.h>
#include <string.h>

static INIT_ONCE initialization = INIT_ONCE_STATIC_INIT;
static SRWLOCK diagnostic_lock = SRWLOCK_INIT;
static VapeUiLoadStatus *status = NULL;
static HANDLE mapping = NULL;
static volatile LONG fatal_message = 0;

static BOOL CALLBACK connect_status(PINIT_ONCE once, PVOID parameter,
                                    PVOID *context) {
  wchar_t name[96];
  FILETIME created, exited, kernel, user;
  (void)once;
  (void)parameter;
  (void)context;
  swprintf_s(name, 96, L"Local\\VapeUI.Load.%lu", GetCurrentProcessId());
  mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name);
  if (mapping) {
    status = (VapeUiLoadStatus *)MapViewOfFile(mapping,
                                               FILE_MAP_READ | FILE_MAP_WRITE,
                                               0, 0, sizeof(VapeUiLoadStatus));
    if (status &&
        GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel,
                        &user) &&
        status->magic == VAPE_UI_STATUS_MAGIC &&
        status->size == sizeof(*status) &&
        status->pid == GetCurrentProcessId() &&
        status->creation_time ==
            (((uint64_t)created.dwHighDateTime << 32) | created.dwLowDateTime))
      return TRUE;
    if (status)
      UnmapViewOfFile(status);
    CloseHandle(mapping);
    mapping = NULL;
    status = NULL;
  }
  return TRUE;
}
static void initialize(void) {
  InitOnceExecuteOnce(&initialization, connect_status, NULL, NULL);
}
static void diagnostic(const char *text) {
  initialize();
  if (!status || !text || status->state != VapeUiRunning)
    return;
  AcquireSRWLockExclusive(&diagnostic_lock);
  InterlockedIncrement(&status->diagnostic_revision);
  strncpy_s(status->diagnostic, sizeof(status->diagnostic), text, _TRUNCATE);
  MemoryBarrier();
  InterlockedIncrement(&status->diagnostic_revision);
  ReleaseSRWLockExclusive(&diagnostic_lock);
}
void VapeUiReportProgress(int step) {
  initialize();
  if (status && status->state == VapeUiRunning)
    InterlockedExchange(&status->stage, step < 1 ? 1 : step > 29 ? 29 : step);
}
void VapeUiReportCompleted(void) {
  initialize();
  if (status && !fatal_message) {
    InterlockedExchange(&status->stage, 30);
    InterlockedExchange(&status->state, VapeUiSucceeded);
  }
}
void VapeUiReportFailure(const char *message) {
  initialize();
  if (status) {
    if (!fatal_message)
      diagnostic(message);
    InterlockedExchange(&status->state, VapeUiFailed);
  }
}
void VapeUiReportLog(const wchar_t *message) {
  char text[2048];
  if (!message)
    return;
  if (WideCharToMultiByte(CP_UTF8, 0, message, -1, text, sizeof(text), NULL,
                          NULL) == 0)
    return;
  diagnostic(text);
  if (strstr(text, "UNSUPPORTED:") != NULL) {
    InterlockedExchange(&fatal_message, 1);
    VapeUiReportFailure(text);
  }
}
