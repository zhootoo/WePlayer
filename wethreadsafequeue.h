#ifndef WETHREADSAFEQUEUE_H
#define WETHREADSAFEQUEUE_H
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <queue>
#include <utility>

// 有界队列通过背压限制内存；取消谓词在持锁时执行，只能读取原子状态。
template <class T> class WeThreadSafeQueue
{
public:
    explicit WeThreadSafeQueue(std::size_t capacity = 128) : capacity_(capacity) {}
    template <class Cancel> bool push(T value, Cancel cancelled)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait(lock, [&] { return closed_ || cancelled() || queue_.size() < capacity_; });
        if (closed_ || cancelled())
            return false;
        queue_.push(std::move(value));
        changed_.notify_all();
        return true;
    }
    bool push(T value)
    {
        return push(std::move(value), [] { return false; });
    }
    bool waitAndPop(T &value)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait(lock, [&] { return closed_ || !queue_.empty(); });
        if (queue_.empty())
            return false;
        value = std::move(queue_.front());
        queue_.pop();
        changed_.notify_all();
        return true;
    }
    bool tryPop(T &value)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty())
            return false;
        value = std::move(queue_.front());
        queue_.pop();
        changed_.notify_all();
        return true;
    }
    bool peek(T &value) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty())
            return false;
        value = queue_.front();
        return true;
    }
    void clear()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_ = {};
        changed_.notify_all();
    }
    void close()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        closed_ = true;
        changed_.notify_all();
    }
    void reset()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_ = {};
        closed_ = false;
        changed_.notify_all();
    }
    // 取消状态由外部原子变量维护，改变状态后必须唤醒等待中的生产者。
    void wake()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        changed_.notify_all();
    }
    bool empty() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::queue<T> queue_;
    std::size_t capacity_;
    bool closed_ = false;
};
#endif
