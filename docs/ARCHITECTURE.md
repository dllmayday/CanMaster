# Architecture

```text
CanMaster.exe ---- VirtualCan.dll ----+---- shared mapping (Local\\VirtualCan_<bus>_SHM)
VirtualECU.exe --- VirtualCan.dll ----+---- named mutex (serialized queue access)
OtherProcess.exe - VirtualCan.dll ----+---- named event per client slot
```

Each client has a fixed-size ring queue in the shared mapping. `VC_Send` takes the named mutex, copies one frame to every other active slot, advances each queue head and signals the corresponding named event. `VC_Receive` drains its own queue under the mutex and waits on its event when empty. Filters are process-local and are applied on dequeue.

The implementation is intentionally user-mode only: it is suitable for test applications that can link the DLL, but is not a kernel network interface and cannot be opened by SocketCAN/third-party hardware APIs.
