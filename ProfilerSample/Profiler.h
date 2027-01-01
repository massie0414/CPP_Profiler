#pragma once

#include <array>
#include <chrono>
#include <cstddef>

#include "ScopeTimer.h"

// 計測する区間。1フレームに1回ずつ通る。
enum class Section
{
    Frame,       // フレーム全体
    Update,      // 更新
    Physics,     // 物理
    BroadPhase,  // 物理の中の、衝突候補の抽出
    NarrowPhase, // 物理の中の、詳細な衝突判定
    Response,    // 物理の中の、衝突後の応答
    RenderPrep,  // 描画準備
    Count,
};

constexpr std::size_t kSectionCount = static_cast<std::size_t>(Section::Count);
constexpr double kFrameBudgetMs = 1000.0 / 60.0; // 60 FPSでの1フレームの時間

// 1フレーム分の計測結果
struct FrameRecord
{
    struct Sample
    {
        double startMs = 0.0;   // フレームの先頭から、区間に入るまでの時間
        double elapsedMs = 0.0; // 区間の経過時間
    };

    using Clock = std::chrono::steady_clock;

    Clock::time_point frameStart = Clock::now();
    std::array<Sample, kSectionCount> samples{};

    unsigned number = 0;
    std::size_t enemyCount = 0;
    std::size_t candidateCount = 0; // 衝突候補の組の数
    std::size_t contactCount = 0;   // 実際に重なっていた組の数

    Sample& operator[](Section section) { return samples[static_cast<std::size_t>(section)]; }
    const Sample& operator[](Section section) const { return samples[static_cast<std::size_t>(section)]; }
};

// 区間の開始位置と経過時間を、FrameRecordに記録する
class ProfileScope
{
public:
    ProfileScope(FrameRecord& record, Section section)
        : timer_(record[section].elapsedMs)
    {
        record[section].startMs =
            std::chrono::duration<double, std::milli>(FrameRecord::Clock::now() - record.frameStart).count();
    }

private:
    ScopeTimer timer_;
};

// 直近のフレームの計測結果。古いものから上書きする。
class ProfileHistory
{
public:
    static constexpr std::size_t kCapacity = 200;

    void Push(const FrameRecord& record)
    {
        records_[next_] = record;
        next_ = (next_ + 1) % kCapacity;
        if (size_ < kCapacity)
        {
            ++size_;
        }
    }

    std::size_t Size() const { return size_; }

    // 0が最も古いフレーム
    const FrameRecord& At(std::size_t index) const
    {
        return records_[(next_ + kCapacity - size_ + index) % kCapacity];
    }

    // 最も遅かったフレームの位置
    std::size_t FindSlowest() const
    {
        std::size_t slowest = 0;
        for (std::size_t i = 1; i < size_; ++i)
        {
            if (At(i)[Section::Frame].elapsedMs > At(slowest)[Section::Frame].elapsedMs)
            {
                slowest = i;
            }
        }
        return slowest;
    }

    double Average(Section section) const
    {
        double total = 0.0;
        for (std::size_t i = 0; i < size_; ++i)
        {
            total += At(i)[section].elapsedMs;
        }
        return size_ > 0 ? total / static_cast<double>(size_) : 0.0;
    }

    double Max(Section section) const
    {
        double result = 0.0;
        for (std::size_t i = 0; i < size_; ++i)
        {
            const double value = At(i)[section].elapsedMs;
            result = value > result ? value : result;
        }
        return result;
    }

private:
    std::array<FrameRecord, kCapacity> records_{};
    std::size_t next_ = 0;
    std::size_t size_ = 0;
};
