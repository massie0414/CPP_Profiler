#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include "Profiler.h"

// 計測される側の処理。たくさんの敵が動き回り、ぶつかると押し合う。
namespace Game
{
    constexpr int kStageWidth = 500;
    constexpr int kStageHeight = 480;
    constexpr float kEnemyRadius = 3.0f;
    constexpr std::size_t kBaseEnemyCount = 400;  // 最初からいる敵の数
    constexpr std::size_t kMaxEnemyCount = 6000;
    constexpr float kWaveLifeTime = 4.0f;         // 一斉に出現した敵が消えるまでの秒数

    struct Enemy
    {
        float x;
        float y;
        float vx;
        float vy;
        float life;  // 残り秒数
        bool isWave; // 一斉に出現した敵ならtrue。falseの敵は消えない。
    };

    // 衝突候補を抽出する方法
    enum class BroadPhaseType
    {
        Grid,       // 画面をマス目に分け、同じマスと隣のマスの敵だけを候補にする
        BruteForce, // すべての組み合わせを候補にする
    };

    class World
    {
    public:
        World()
        {
            std::uniform_real_distribution<float> x(kEnemyRadius, kStageWidth - kEnemyRadius);
            std::uniform_real_distribution<float> y(kEnemyRadius, kStageHeight - kEnemyRadius);
            for (std::size_t i = 0; i < kBaseEnemyCount; ++i)
            {
                AddEnemy(x(random_), y(random_), false);
            }
        }

        // 次のUpdateで、敵を一斉に出現させる
        void RequestWave(std::size_t count) { requestedWave_ += count; }

        void Update(float deltaTime, BroadPhaseType broadPhase, FrameRecord& record)
        {
            {
                const ProfileScope scope(record, Section::Update);
                SpawnWave();
                MoveEnemies(deltaTime);
            }
            {
                const ProfileScope physicsScope(record, Section::Physics);
                {
                    const ProfileScope scope(record, Section::BroadPhase);
                    candidates_.clear();
                    if (broadPhase == BroadPhaseType::Grid)
                    {
                        FindCandidatesByGrid();
                    }
                    else
                    {
                        FindCandidatesByBruteForce();
                    }
                }
                {
                    const ProfileScope scope(record, Section::NarrowPhase);
                    TestCandidates();
                }
                {
                    const ProfileScope scope(record, Section::Response);
                    PushApart();
                }
            }

            record.enemyCount = enemies_.size();
            record.candidateCount = candidates_.size();
            record.contactCount = contacts_.size();
        }

        const std::vector<Enemy>& GetEnemies() const { return enemies_; }

    private:
        struct Pair
        {
            std::uint16_t a;
            std::uint16_t b;
        };

        struct Contact
        {
            Pair pair;
            float normalX; // aからbへの向き
            float normalY;
            float depth;
        };

        struct Push
        {
            float x;
            float y;
        };

        // マスの大きさは敵の直径より大きいので、隣のマスまで調べれば見落とさない
        static constexpr int kCellSize = 8;
        static constexpr int kColumns = (kStageWidth + kCellSize - 1) / kCellSize;
        static constexpr int kRows = (kStageHeight + kCellSize - 1) / kCellSize;
        static constexpr std::size_t kCellCount = static_cast<std::size_t>(kColumns) * kRows;

        // --------------------------------------------------------
        // 更新
        // --------------------------------------------------------
        void AddEnemy(float x, float y, bool isWave)
        {
            std::uniform_real_distribution<float> angle(0.0f, 6.2831853f);
            std::uniform_real_distribution<float> speed(30.0f, 70.0f);
            const float a = angle(random_);
            const float s = speed(random_);
            enemies_.push_back({ x, y, std::cos(a) * s, std::sin(a) * s, kWaveLifeTime, isWave });
        }

        // 狭い範囲に、まとめて出現させる
        void SpawnWave()
        {
            if (requestedWave_ == 0)
            {
                return;
            }

            std::uniform_real_distribution<float> centerX(kStageWidth * 0.3f, kStageWidth * 0.7f);
            std::uniform_real_distribution<float> centerY(kStageHeight * 0.3f, kStageHeight * 0.7f);
            std::uniform_real_distribution<float> offset(-14.0f, 14.0f);
            const float x = centerX(random_);
            const float y = centerY(random_);
            const std::size_t count = std::min(requestedWave_, kMaxEnemyCount - enemies_.size());
            for (std::size_t i = 0; i < count; ++i)
            {
                AddEnemy(x + offset(random_), y + offset(random_), true);
            }
            requestedWave_ = 0;
        }

        void MoveEnemies(float deltaTime)
        {
            for (Enemy& enemy : enemies_)
            {
                enemy.x += enemy.vx * deltaTime;
                enemy.y += enemy.vy * deltaTime;
                if (enemy.isWave)
                {
                    enemy.life -= deltaTime;
                }
                KeepInStage(enemy);
            }
            std::erase_if(enemies_, [](const Enemy& enemy) { return enemy.life <= 0.0f; });
        }

        static void KeepInStage(Enemy& enemy)
        {
            constexpr float kRight = kStageWidth - kEnemyRadius;
            constexpr float kBottom = kStageHeight - kEnemyRadius;
            if (enemy.x < kEnemyRadius) { enemy.x = kEnemyRadius; enemy.vx = std::abs(enemy.vx); }
            if (enemy.x > kRight) { enemy.x = kRight; enemy.vx = -std::abs(enemy.vx); }
            if (enemy.y < kEnemyRadius) { enemy.y = kEnemyRadius; enemy.vy = std::abs(enemy.vy); }
            if (enemy.y > kBottom) { enemy.y = kBottom; enemy.vy = -std::abs(enemy.vy); }
        }

        // --------------------------------------------------------
        // 物理: 衝突候補の抽出
        // --------------------------------------------------------
        void FindCandidatesByBruteForce()
        {
            for (std::size_t a = 0; a < enemies_.size(); ++a)
            {
                for (std::size_t b = a + 1; b < enemies_.size(); ++b)
                {
                    AddCandidate(a, b);
                }
            }
        }

        void FindCandidatesByGrid()
        {
            // マスごとの敵の数を数え、敵の番号をマスの順に並べる。
            // マスcの敵は、cellItems_のcellStart_[c]からcellStart_[c + 1]の手前まで。
            const auto cellOf = [](const Enemy& enemy)
            {
                return static_cast<std::size_t>(enemy.y / kCellSize) * kColumns + static_cast<std::size_t>(enemy.x / kCellSize);
            };
            cellStart_.fill(0);
            for (const Enemy& enemy : enemies_)
            {
                ++cellStart_[cellOf(enemy)];
            }
            std::size_t total = 0;
            for (std::size_t& start : cellStart_)
            {
                total += start;
                start = total;
            }
            cellItems_.resize(enemies_.size());
            for (std::size_t i = 0; i < enemies_.size(); ++i)
            {
                cellItems_[--cellStart_[cellOf(enemies_[i])]] = i;
            }

            for (int row = 0; row < kRows; ++row)
            {
                for (int column = 0; column < kColumns; ++column)
                {
                    const std::size_t cell = CellIndex(column, row);
                    for (std::size_t i = cellStart_[cell]; i < cellStart_[cell + 1]; ++i)
                    {
                        for (std::size_t j = i + 1; j < cellStart_[cell + 1]; ++j)
                        {
                            AddCandidate(cellItems_[i], cellItems_[j]);
                        }
                    }
                    // 同じ組を2回調べないよう、隣のマスは右と下の4つだけを見る
                    AddCellPairs(cell, column + 1, row);
                    AddCellPairs(cell, column - 1, row + 1);
                    AddCellPairs(cell, column, row + 1);
                    AddCellPairs(cell, column + 1, row + 1);
                }
            }
        }

        static std::size_t CellIndex(int column, int row)
        {
            return static_cast<std::size_t>(row) * kColumns + static_cast<std::size_t>(column);
        }

        void AddCellPairs(std::size_t cell, int otherColumn, int otherRow)
        {
            if (otherColumn < 0 || otherColumn >= kColumns || otherRow >= kRows)
            {
                return;
            }
            const std::size_t other = CellIndex(otherColumn, otherRow);
            for (std::size_t i = cellStart_[cell]; i < cellStart_[cell + 1]; ++i)
            {
                for (std::size_t j = cellStart_[other]; j < cellStart_[other + 1]; ++j)
                {
                    AddCandidate(cellItems_[i], cellItems_[j]);
                }
            }
        }

        void AddCandidate(std::size_t a, std::size_t b)
        {
            candidates_.push_back({ static_cast<std::uint16_t>(a), static_cast<std::uint16_t>(b) });
        }

        // --------------------------------------------------------
        // 物理: 詳細な衝突判定
        // --------------------------------------------------------
        void TestCandidates()
        {
            contacts_.clear();
            for (const Pair pair : candidates_)
            {
                const float dx = enemies_[pair.b].x - enemies_[pair.a].x;
                const float dy = enemies_[pair.b].y - enemies_[pair.a].y;
                const float distanceSq = dx * dx + dy * dy;
                constexpr float kDiameter = kEnemyRadius * 2.0f;
                if (distanceSq >= kDiameter * kDiameter)
                {
                    continue;
                }

                const float distance = std::sqrt(distanceSq);
                if (distance > 0.0001f)
                {
                    contacts_.push_back({ pair, dx / distance, dy / distance, kDiameter - distance });
                }
                else
                {
                    contacts_.push_back({ pair, 1.0f, 0.0f, kDiameter });
                }
            }
        }

        // --------------------------------------------------------
        // 物理: 衝突後の応答
        // --------------------------------------------------------
        void PushApart()
        {
            pushes_.assign(enemies_.size(), {});
            for (const Contact& contact : contacts_)
            {
                const float x = contact.normalX * contact.depth * 0.5f;
                const float y = contact.normalY * contact.depth * 0.5f;
                pushes_[contact.pair.a].x -= x;
                pushes_[contact.pair.a].y -= y;
                pushes_[contact.pair.b].x += x;
                pushes_[contact.pair.b].y += y;
            }

            constexpr float kMaxPush = 8.0f; // 密集した敵が一気に飛び散らないようにする
            for (std::size_t i = 0; i < enemies_.size(); ++i)
            {
                const float length = std::hypot(pushes_[i].x, pushes_[i].y);
                if (length < 0.0001f)
                {
                    continue;
                }

                // 押された向きへ、速さを変えずに進む
                Enemy& enemy = enemies_[i];
                const float normalX = pushes_[i].x / length;
                const float normalY = pushes_[i].y / length;
                const float push = std::min(length, kMaxPush);
                const float speed = std::hypot(enemy.vx, enemy.vy);
                enemy.x += normalX * push;
                enemy.y += normalY * push;
                enemy.vx = normalX * speed;
                enemy.vy = normalY * speed;
                KeepInStage(enemy);
            }
        }

        std::mt19937 random_{ 12345 };
        std::vector<Enemy> enemies_;
        std::size_t requestedWave_ = 0;

        std::array<std::size_t, kCellCount + 1> cellStart_{};
        std::vector<std::size_t> cellItems_;
        std::vector<Pair> candidates_;
        std::vector<Contact> contacts_;
        std::vector<Push> pushes_;
    };
}
