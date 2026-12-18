# Windows Virtual CAN Bus (第一版源码工程)

独立用户态 Windows 虚拟 CAN 总线。多个进程加载 `VirtualCan.dll` 后使用同一命名总线；每个进程拥有独立接收队列，发送帧广播给其他连接进程。

## 项目内容

- `VirtualCan.dll` / `VirtualCan/include/VirtualCan.h`：C ABI 公共 API。
- Win32 文件映射共享内存、命名互斥量、每客户端命名事件；最多 32 个客户端，每客户端 255 帧有效队列容量（环形队列保留一个空槽）。
- CAN / CAN FD 帧结构、发送/接收、ID+掩码+帧标志过滤。
- `CanMaster.exe`：Qt Widgets 测试程序，原始 CAN/CAN FD 发送、接收列表、DBC 导入及接收信号解码、按 DBC 信号物理值发送。
- `VirtualECU.exe`：独立进程示例，周期心跳、收到 0x100 时应答 0x101。
- `third_party/As_dbc`：原样集成用户提供的 As_dbc 源码。
- `third_party/dbcppp/mingw64`：原样集成用户提供的预编译 MinGW64 dbcppp 文件。

## 构建环境

需 Windows 10/11 x64、Qt 6（建议使用 As_dbc 原包注明的 Qt 6.8.3 / MinGW 13.1 x86_64-posix-seh）、CMake 3.21+、Ninja 或 MinGW Makefiles。

```powershell
cmake --preset mingw-gcc-debug
cmake --build --preset mingw-gcc-debug

cmake --preset mingw-gcc-release
cmake --build --preset mingw-gcc-release
```


若使用 Qt Creator，直接打开根目录 `CMakeLists.txt`，选择 Qt 6 MinGW 64-bit Kit。

## 启动

在两个终端分别运行：

```powershell
.\build\VirtualECU.exe Default
.\build\CanMaster.exe
```

CanMaster 连接总线名 `Default`。其他独立进程只需调用 `VC_Open("Default", &handle)` 即可加入。

## 公共 API 简例

```cpp
VC_Handle* bus = nullptr;
if (VC_Open("Default", &bus) == VC_OK) {
    VC_Frame f{};
    f.id = 0x123;
    f.length = f.dlc = 2;
    f.data[0] = 0x12; f.data[1] = 0x34;
    VC_Send(bus, &f);
    VC_Frame rx{};
    if (VC_Receive(bus, &rx, 1000) == VC_OK) { /* process rx */ }
    VC_Close(bus);
}
```

## 重要限制 / 已知事项

1. 本交付是**源码工程包**，不是已在 Windows 上编译通过的二进制发布包。当前执行容器为 Linux，没有 Windows MinGW + Qt6 工具链，不能代替目标机编译验证。
2. 用户提供的 `dbcppp.zip` 中有 `libdbcppp.dll`、`libdbcppp.dll.a`、`libxmlmm.dll`，但没有 `libxml2.dll`、`libiconv-2.dll`、`libcharset-1.dll`、`libz-1.dll`。As_dbc 原始 `dbcppp.cmake` 指明了这些运行时依赖；本包保留其自动部署逻辑，缺失时会给出 CMake warning。需要从与该 dbcppp 构建版本匹配的 MinGW64 依赖包补齐，否则 DBC 运行时加载可能失败。
3. 首版共享内存总线为同一 Windows 会话内的 `Local\\` 命名对象。不同 Windows 登录会话不共享。没有实现跨会话 ACL、持久化、远程网络桥接或内核 CAN 设备驱动。
4. 每客户端队列满时丢弃最旧帧并累计内部 dropped 计数；当前公共 API 尚未暴露 dropped 统计。进程异常退出可能遗留 PID 槽位，本版没有自动回收崩溃客户端槽位，重启总线名/系统可清理。
5. DBC 信号编码首版按 Intel / Motorola Sawtooth 位序处理普通数值信号；不支持复用子信号选择值自动推导、多路复用条件校验、浮点信号专用打包和超范围策略。建议发送前校验物理值范围。接收解码使用 As_dbc / dbcppp。
6. CAN FD BRS/ESI 可通过帧 flags 设置；当前 CanMaster UI 仅提供 CAN/CAN FD 与标准/扩展选择，未单独展示 BRS/ESI、RTR。
7. API 是进程间虚拟总线，不会连接真实 ZLG/Vector 等物理 CAN 硬件；可由上层硬件桥接进程转发。

## API 语义

- `VC_Open`：加入指定命名总线。
- `VC_Send`：将帧广播到总线上除发送者外的所有活动客户端。
- `VC_Receive`：从当前客户端私有 FIFO 取帧，支持超时；`INFINITE` 表示无限等待。
- `VC_SetFilters`：设置 OR 关系过滤器；ID 命中 `(frame.id & mask) == (filter.id & mask)` 且 flags mask 命中才接收。
- `VC_Close`：释放客户端槽位和 Windows 内核对象。

许可：本工程自身示例代码按 MIT License；第三方 As_dbc/dbcppp 按各自上游许可使用，见对应上游文件/发行包。
