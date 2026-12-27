// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <mutex>

/// Between a worker that may still replace files of a game and a player who starts the game
/// without waiting for it: what the worker does inside Run is over before Close returns, and
/// after that nothing is replaced any more.
class ArnixStartGate {
public:
    bool Run(const std::function<void()>& replace) {
        std::scoped_lock lock{mutex};
        if (!closed) {
            replace();
        }
        return !closed;
    }

    void Close() {
        std::scoped_lock lock{mutex};
        closed = true;
    }

    bool IsClosed() {
        std::scoped_lock lock{mutex};
        return closed;
    }

private:
    std::mutex mutex;
    bool closed = false;
};
