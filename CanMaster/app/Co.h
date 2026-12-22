#ifndef CANMASTER_APP_CO_H
#define CANMASTER_APP_CO_H

#include <QObject>
#include <QTimer>

#include <coroutine>
#include <cstdio>
#include <exception>
#include <utility>

/*!
 * \file Co.h
 * \brief 极简协程运行时（C++20），供各视图的刷新/发送循环使用
 *
 * 为什么需要：界面刷新一旦写成"一次性插 N 万行"，主线程就被占满，
 * 期间点击/滚动/拖动停靠窗口都会卡顿。这里把刷新拆成
 *   while (...) { co_await co::sleepFor(this, 16); 处理一批; }
 * 的形式：每处理一批就回到事件循环，Qt 得以处理输入与重绘。
 *
 * 约定：
 *  - 协程返回值存进成员 co::Task，由该成员独占协程帧，析构即回收；
 *  - 协程结束后帧不会自毁（final_suspend 挂起），所以 Task 句柄一直有效；
 *  - 不要把仍在运行（挂在 sleep 上）的 Task 覆盖掉：覆盖会销毁帧，
 *    而它遗留的 QTimer 回调仍会 resume 这块已释放的内存。用 *_active 标志
 *    确保上一轮协程真正退出后才启动新一轮；
 *  - 所有等待都绑定一个 QObject 作为生命周期上下文：对象销毁后等待不再恢复，
 *    协程帧由持有它的 co::Task 成员析构时释放，不会悬挂访问；
 *  - co_await co::sleepFor(ctx, ms) 返回 bool：false 表示上下文已销毁，
 *    协程应立即 co_return，且此后不得再访问该对象。
 */
namespace co {

class Task
{
public:
    struct promise_type {
        Task get_return_object() noexcept
        {
            return Task(std::coroutine_handle<promise_type>::from_promise(*this));
        }
        std::suspend_never initial_suspend() noexcept { return {}; }
        // 协程结束后仍保留帧，句柄始终有效，由 Task 析构时统一 destroy。
        // （若用 suspend_never，帧会在 resume 返回前自毁，Task 里的句柄变悬挂，
        //   之后的赋值/析构就是 double free——Debug 版会直接报堆损坏。）
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_void() noexcept {}
        void unhandled_exception()
        {
            // 视图协程里不允许异常逃逸：打印后终止该协程
            try {
                throw;
            } catch (const std::exception &e) {
                std::fprintf(stderr, "[co] unhandled exception: %s\n", e.what());
            } catch (...) {
                std::fprintf(stderr, "[co] unhandled exception\n");
            }
        }
    };

    Task() = default;
    explicit Task(std::coroutine_handle<promise_type> h) : m_handle(h) {}
    Task(Task &&other) noexcept : m_handle(other.m_handle) { other.m_handle = {}; }
    Task &operator=(Task &&other) noexcept
    {
        if (this != &other) {
            if (m_handle)
                m_handle.destroy();
            m_handle = other.m_handle;
            other.m_handle = {};
        }
        return *this;
    }
    Task(const Task &) = delete;
    Task &operator=(const Task &) = delete;

    ~Task()
    {
        if (m_handle)
            m_handle.destroy();
    }

    /// 句柄是否有效（协程帧是否存在；协程跑完后仍为 true，直到 Task 析构）
    bool valid() const { return static_cast<bool>(m_handle); }

private:
    std::coroutine_handle<promise_type> m_handle{};
};

/*!
 * \brief 基于 QTimer 的挂起点
 *
 * ctx 为 nullptr 或 ms<=0 时不挂起，直接继续。
 * 上下文 QObject 被销毁时定时器连接随之断开，协程保持挂起，
 * await_resume() 永远不会被调用（协程帧由 Task 析构回收）。
 */
class SleepAwaiter
{
public:
    SleepAwaiter(QObject *ctx, int ms) : m_ctx(ctx), m_ms(ms) {}

    bool await_ready() const noexcept { return m_ctx == nullptr || m_ms <= 0; }

    void await_suspend(std::coroutine_handle<> handle)
    {
        QTimer::singleShot(m_ms, m_ctx, [this, handle]() {
            m_fired = true;
            handle.resume();
        });
    }

    /// true = 正常唤醒；false = 上下文已销毁（不会发生，见类注释）
    bool await_resume() const noexcept { return m_fired; }

private:
    QObject *m_ctx = nullptr;
    int m_ms = 0;
    bool m_fired = false;
};

/// 等待 ms 毫秒（在此期间界面保持可交互）
inline SleepAwaiter sleepFor(QObject *ctx, int ms) { return SleepAwaiter(ctx, ms); }

/// 让出一次事件循环（等价于 sleepFor(ctx, 1)）
inline SleepAwaiter yieldToGui(QObject *ctx) { return SleepAwaiter(ctx, 1); }

} // namespace co

#endif // CANMASTER_APP_CO_H
