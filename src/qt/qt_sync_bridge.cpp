#include "vioavr/qt/qt_sync_bridge.hpp"

namespace vioavr::qt {

QtSyncBridge::QtSyncBridge(QObject* parent) : QObject(parent) {}

QtSyncBridge::~QtSyncBridge()
{
    std::unique_lock lock(mutex_);
    stopped_ = true;
    resumed_ = true;
    cv_.notify_all();
    waiters_done_cv_.wait(lock, [this] { return active_waiters_ == 0; });
}

void QtSyncBridge::on_reset() noexcept
{
    {
        std::lock_guard lock(mutex_);
        resumed_ = false;
        pin_changes_.clear();
    }
    try {
        emit resetObserved();
    } catch (...) {
    }
}

void QtSyncBridge::on_cycles_advanced(const core::u64 total_cycles, const core::u64 delta_cycles) noexcept
{
    try {
        emit cyclesAdvanced(total_cycles, delta_cycles);
    } catch (...) {
    }
}

bool QtSyncBridge::should_pause(const core::u64 total_cycles) const noexcept
{
    (void)total_cycles;
    // By default, the bridge doesn't define its own pause points.
    // An external policy or UI interaction would trigger pauses.
    return false;
}

void QtSyncBridge::wait_until_resumed()
{
    {
        std::unique_lock lock(mutex_);
        if (stopped_) {
            return;
        }
        if (resumed_) {
            resumed_ = false;
            return;
        }
    }

    emit pausedChanged(true);

    bool was_stopped = false;
    {
        std::unique_lock lock(mutex_);
        if (stopped_) {
            was_stopped = true;
        } else if (resumed_) {
            resumed_ = false;
        } else {
            ++active_waiters_;
            cv_.wait(lock, [this] { return resumed_ || stopped_; });
            --active_waiters_;
            if (stopped_) {
                was_stopped = true;
                if (active_waiters_ == 0) {
                    waiters_done_cv_.notify_all();
                }
            } else {
                resumed_ = false;
            }
        }
    }

    if (!was_stopped) {
        emit pausedChanged(false);
    }
}

void QtSyncBridge::on_pin_state_changed(const core::PinStateChange& change) noexcept
{
    try {
        {
            std::lock_guard lock(mutex_);
            pin_changes_.push_back(change);
        }
        emit pinStateChanged(
            QString::fromUtf8(change.port_name.data(), static_cast<qsizetype>(change.port_name.size())),
            change.bit_index,
            change.level,
            change.cycle_stamp);
    } catch (...) {
    }
}

void QtSyncBridge::resume()
{
    {
        std::lock_guard lock(mutex_);
        resumed_ = true;
    }
    cv_.notify_one();
}

std::vector<core::PinStateChange> QtSyncBridge::consume_pin_changes()
{
    std::lock_guard lock(mutex_);
    std::vector<core::PinStateChange> changes;
    std::swap(changes, pin_changes_);
    return changes;
}

}  // namespace vioavr::qt
