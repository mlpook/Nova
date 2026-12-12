#pragma once
// The lock around the shared Direct3D immediate context. A glass worker owns
// its surface windows, so while it waits for this lock it still has to answer
// its widget's z-order requests: another worker's frame or a capture rebuild
// can hold the lock for many milliseconds, and until the worker answers, the
// glass stays where the widget just left.
#include <windows.h>
#include <mutex>

namespace lume::material {
class ContextMutex {
 public:
  ContextMutex() : handle_(CreateMutexW(nullptr, FALSE, nullptr)) {}
  ~ContextMutex() { if (handle_) CloseHandle(handle_); }
  ContextMutex(const ContextMutex&) = delete;
  ContextMutex& operator=(const ContextMutex&) = delete;
  void lock() { WaitForSingleObject(handle_, INFINITE); }
  bool try_lock() { return WaitForSingleObject(handle_, 0) == WAIT_OBJECT_0; }
  void unlock() { ReleaseMutex(handle_); }
  HANDLE Handle() const { return handle_; }
 private:
  HANDLE handle_;
};

// Dispatches the queued messages with this id, for any window of the thread.
inline void DispatchQueued(UINT message) {
  MSG pending{};
  while (PeekMessageW(&pending, nullptr, message, message, PM_REMOVE)) DispatchMessageW(&pending);
}

// Locks, dispatching `message` whenever it arrives during the wait.
inline void LockDispatching(std::unique_lock<ContextMutex>& lock, UINT message) {
  const HANDLE handle = lock.mutex()->Handle();
  for (;;) {
    const DWORD wait = MsgWaitForMultipleObjectsEx(1, &handle, INFINITE, QS_POSTMESSAGE, 0);
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED_0) {
      lock = std::unique_lock<ContextMutex>(*lock.mutex(), std::adopt_lock);
      return;
    }
    if (wait != WAIT_OBJECT_0 + 1) { lock.lock(); return; }
    DispatchQueued(message);
  }
}
}  // namespace lume::material
