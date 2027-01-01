#pragma once

#include <chrono>

// スコープに入ってから抜けるまでの経過時間（ミリ秒）を計測する。
// 記事に載せているScopeTimerと同じ実装。
class ScopeTimer
{
public:
    explicit ScopeTimer(double& elapsedMs)
        : elapsedMs_(elapsedMs), start_(Clock::now())
    {
    }

    ~ScopeTimer()
    {
        elapsedMs_ = std::chrono::duration<double, std::milli>(Clock::now() - start_).count();
    }

    ScopeTimer(const ScopeTimer&) = delete;
    ScopeTimer& operator=(const ScopeTimer&) = delete;

private:
    using Clock = std::chrono::steady_clock;
    double& elapsedMs_;
    Clock::time_point start_;
};
