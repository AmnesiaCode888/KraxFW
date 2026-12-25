#pragma once

#include <cstdint>

namespace krax {

// Manual grid. Each visit commits one reading, so walking to the next position
// cannot silently change the cell that the user just finished measuring.
class SignalMap {
public:
    static constexpr int cols = 13, rows = 9;
    static constexpr int8_t empty = -127;
    static constexpr uint8_t required = 3;
    static constexpr uint32_t timeoutMs = 5000;
    enum class State : uint8_t { Idle, Sampling, Saved, Lost };

    State state() const { return state_; }
    uint8_t progress() const { return count_; }
    bool started() const { return state_ != State::Idle; }
    int x() const { return x_; }
    int y() const { return y_; }
    int bestX() const { return bestX_; }
    int bestY() const { return bestY_; }
    int8_t value(int x, int y) const {
        return started() && x >= 0 && x < cols && y >= 0 && y < rows ? cells_[y][x] : empty;
    }

    void invalidate() { *this = SignalMap{}; }

    void begin(uint32_t sweep, uint32_t now) {
        for (auto& row : cells_) for (auto& cell : row) cell = empty;
        x_ = cols / 2;
        y_ = rows / 2;
        bestX_ = bestY_ = -1;
        startVisit(sweep, now);
    }

    void resume(uint32_t sweep, uint32_t now) {
        if (!started()) begin(sweep, now);
        else startVisit(sweep, now);
    }

    bool move(int dx, int dy, uint32_t sweep, uint32_t now) {
        if (!started() || !((dx == 0 && (dy == -1 || dy == 1)) ||
                            (dy == 0 && (dx == -1 || dx == 1)))) return false;
        if (x_ + dx < 0 || x_ + dx >= cols || y_ + dy < 0 || y_ + dy >= rows) return false;
        x_ += dx;
        y_ += dy;
        startVisit(sweep, now);
        return true;
    }

    // The sweep ID is assigned at start, before any results arrive. Reject the
    // in-flight sweep on a step, a reset or reopening the grid. Accept at most
    // one observation per sweep, including across uint32_t rollover.
    bool update(uint32_t now, uint32_t sweep, int dbm = empty, uint32_t sweepAgeMs = 0) {
        if (!started()) return false;
        bool changed = false;
        if (state_ != State::Lost && now - lastMs_ >= timeoutMs) {
            // A dropout cancels an unfinished batch, never a saved visit.
            if (state_ != State::Saved) count_ = 0;
            state_ = State::Lost;
            changed = true;
        }
        const uint32_t delta = sweep - lastSweep_;
        if (delta == 0 || delta >= 0x80000000u || sweepAgeMs >= timeoutMs ||
            dbm < -105 || dbm > -15) return changed;
        lastSweep_ = sweep;
        lastMs_ = now;
        if (count_ == required) {
            const bool recovered = state_ == State::Lost;
            state_ = State::Saved;
            return changed || recovered;
        }
        state_ = State::Sampling;
        samples_[count_++] = static_cast<int8_t>(dbm);
        if (count_ == required) {
            int a = samples_[0], b = samples_[1], c = samples_[2];
            if (a > b) swapValues(a, b);
            if (b > c) swapValues(b, c);
            if (a > b) swapValues(a, b);
            cells_[y_][x_] = static_cast<int8_t>(b);
            state_ = State::Saved;
            refreshBest();
        }
        return true;
    }

private:
    static void swapValues(int& a, int& b) {
        const int tmp = a;
        a = b;
        b = tmp;
    }

    void startVisit(uint32_t sweep, uint32_t now) {
        lastSweep_ = sweep;
        lastMs_ = now;
        count_ = 0;
        state_ = State::Sampling;
    }

    void refreshBest() {
        // Keep the previous marker on equal readings. Re-evaluate the entire
        // small grid when a new visit replaces a formerly strong measurement.
        if (bestX_ < 0) {
            bestX_ = x_;
            bestY_ = y_;
        }
        for (int j = 0; j < rows; ++j) {
            for (int i = 0; i < cols; ++i) {
                if (cells_[j][i] > cells_[bestY_][bestX_]) {
                    bestX_ = i;
                    bestY_ = j;
                }
            }
        }
    }

    int8_t cells_[rows][cols]{};
    int8_t samples_[required]{};
    int x_ = cols / 2, y_ = rows / 2;
    int bestX_ = -1, bestY_ = -1;
    uint32_t lastSweep_ = 0, lastMs_ = 0;
    State state_ = State::Idle;
    uint8_t count_ = 0;
};

} // namespace krax
