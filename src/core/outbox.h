// core/outbox.h - 每连接独立出站队列 + 写线程（两端共用）
//
// 设计要点：
//  - 任何线程（UI / 网络 / 文件 / 截屏）只做 Push（入队即返回），不直接碰 socket 发送；
//  - 写线程唯一负责 send()，队列为空时条件变量休眠，不占用 CPU；
//  - 队列有字节上限：可丢弃消息（屏幕帧）满员直接丢弃最省事；不可丢弃的消息
//    （文件块 / 控制命令）满员时最多等 3 秒让写线程腾出空间，超时返回 false，
//    不会无限阻塞调用方；
//  - 写线程发送失败时 shutdown 该连接，使阻塞中的 recv() 立即返回，由读线程收尾。
//
// 生命周期：Start(sock) → 多次 Push(...) → Stop()（幂等，可在读线程末尾调用）。
// Stop 之后再次 Start 可复用于重连（同一对象重新绑定新 socket）。
#pragma once
#ifndef CIM_CORE_OUTBOX_H
#define CIM_CORE_OUTBOX_H

#include "../../protocol.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace cim {

class Outbox {
public:
    // 单连接允许积压的最大字节数；正常控制/文件传输远低于此值。
    static constexpr size_t kMaxQueuedBytes = 8u * 1024u * 1024u;

    Outbox() = default;
    ~Outbox() { Stop(); }
    Outbox(const Outbox&) = delete;
    Outbox& operator=(const Outbox&) = delete;

    // 绑定一条已连接的 socket 并启动写线程（若已有写线程则忽略）。
    void Start(SOCKET s) {
        std::lock_guard<std::mutex> lk(mu_);
        if (th_.joinable()) return;
        sock_ = s;
        stop_ = false;
        active_.store(true);
        th_ = std::thread([this] { Loop(); });
    }

    // 结束写线程并丢弃未发送的数据；幂等。
    void Stop() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = true;
            q_.clear();
            bytes_ = 0;
        }
        cv_.notify_all();
        if (th_.joinable()) {
            if (th_.get_id() == std::this_thread::get_id()) th_.detach();
            else th_.join();
        }
        active_.store(false);
    }

    bool Active() const { return active_.load(); }

    // 等待已入队的消息全部被写线程发出（或连接失效）。用于“发完 MSG_BYE 再关闭”的场景。
    bool Flush(int timeoutMs) {
        std::unique_lock<std::mutex> lk(mu_);
        return cv_.wait_for(lk, std::chrono::milliseconds(timeoutMs),
                            [&] { return q_.empty() || !active_.load() || stop_; });
    }

    // 入队一条消息。droppable=true 时队列满直接丢弃（返回 true，调用方不必重试）；
    // 返回 false 表示连接已失效或等待超时。
    bool Push(uint8_t type, const void* data, size_t len, bool droppable = false) {
        if (!active_.load()) return false;
        std::string frame = EncodeMsg(type, data, (uint32_t)len);
        std::unique_lock<std::mutex> lk(mu_);
        if (stop_ || !active_.load()) return false;
        if (bytes_ + frame.size() > kMaxQueuedBytes) {
            if (droppable) return true;
            cv_.wait_for(lk, std::chrono::seconds(3), [&] {
                return stop_ || !active_.load() || bytes_ + frame.size() <= kMaxQueuedBytes;
            });
            if (stop_ || !active_.load() || bytes_ + frame.size() > kMaxQueuedBytes) return false;
        }
        bytes_ += frame.size();
        q_.push_back(std::move(frame));
        lk.unlock();
        cv_.notify_all();
        return true;
    }

private:
    bool SendAllFrames(const std::string& frame) {
        const char* p = frame.data();
        size_t left = frame.size();
        while (left > 0) {
            int n = ::send(sock_, p, (int)left, 0);
            if (n <= 0) return false;
            p += n;
            left -= (size_t)n;
        }
        return true;
    }

    void Loop() {
        for (;;) {
            std::string frame;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [&] { return stop_ || !q_.empty(); });
                if (stop_ && q_.empty()) break;
                frame = std::move(q_.front());
                q_.pop_front();
                bytes_ -= frame.size();
            }
            cv_.notify_all();   // 唤醒可能因满队列等待的 Push
            if (!SendAllFrames(frame)) {
                if (!stop_) ::shutdown(sock_, SD_BOTH);   // 唤醒读线程收尾
                break;
            }
        }
        active_.store(false);
        cv_.notify_all();
    }

    SOCKET sock_ = INVALID_SOCKET;
    std::thread th_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::string> q_;
    size_t bytes_ = 0;
    bool stop_ = false;
    std::atomic<bool> active_{false};
};

}  // namespace cim

#endif  // CIM_CORE_OUTBOX_H
