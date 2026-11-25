#pragma once
#include <stdint.h>
#include <windows.h>

#define VAPE_UI_STATUS_MAGIC 0x56554953u
enum VapeUiLoadState {
  VapeUiRunning = 1,
  VapeUiSucceeded = 2,
  VapeUiFailed = 3
};
typedef struct VapeUiLoadStatus {
  uint32_t magic;
  uint32_t size;
  uint32_t pid;
  uint32_t reserved;
  uint64_t creation_time;
  volatile LONG state;
  volatile LONG stage;
  volatile LONG diagnostic_revision;
  char diagnostic[2048];
} VapeUiLoadStatus;

#ifdef __cplusplus
extern "C" {
#endif
void VapeUiReportProgress(int step);
void VapeUiReportCompleted(void);
void VapeUiReportFailure(const char *message);
void VapeUiReportLog(const wchar_t *message);
#ifdef __cplusplus
}
#endif
