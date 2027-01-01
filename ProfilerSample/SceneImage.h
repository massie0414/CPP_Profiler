#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game.h"

// ゲーム画面の画像。CPUで1画素ずつ計算する。
class SceneImage
{
public:
    SceneImage()
    {
        // 中心が明るく、周りがにじんだ円
        for (int y = 0; y < kSpriteSize; ++y)
        {
            for (int x = 0; x < kSpriteSize; ++x)
            {
                const float distance = std::hypot(static_cast<float>(x - kSpriteHalf), static_cast<float>(y - kSpriteHalf));
                const float body = std::clamp(Game::kEnemyRadius + 0.5f - distance, 0.0f, 1.0f);
                const float glow = std::clamp(1.0f - distance / kSpriteHalf, 0.0f, 1.0f) * 0.3f;
                sprite_[static_cast<std::size_t>(y * kSpriteSize + x)] = static_cast<std::uint32_t>(std::max(body, glow) * 256.0f);
            }
        }
    }

    void Render(const std::vector<Game::Enemy>& enemies)
    {
        std::fill(pixels_.begin(), pixels_.end(), kBackground);
        for (const Game::Enemy& enemy : enemies)
        {
            DrawEnemy(static_cast<int>(enemy.x), static_cast<int>(enemy.y), enemy.isWave ? kWaveColor : kBaseColor);
        }
    }

    // 1画素は0xAARRGGBB
    std::uint32_t* GetPixels() { return pixels_.data(); }

private:
    static constexpr int kSpriteHalf = 7;
    static constexpr int kSpriteSize = kSpriteHalf * 2 + 1;
    static constexpr std::uint32_t kBackground = 0xFF242936;
    static constexpr std::uint32_t kBaseColor = 0xFF54BEFF;
    static constexpr std::uint32_t kWaveColor = 0xFFFF7A69;

    void DrawEnemy(int centerX, int centerY, std::uint32_t color)
    {
        const int left = std::max(centerX - kSpriteHalf, 0);
        const int right = std::min(centerX + kSpriteHalf, Game::kStageWidth - 1);
        const int top = std::max(centerY - kSpriteHalf, 0);
        const int bottom = std::min(centerY + kSpriteHalf, Game::kStageHeight - 1);
        for (int y = top; y <= bottom; ++y)
        {
            for (int x = left; x <= right; ++x)
            {
                const int spriteIndex = (y - centerY + kSpriteHalf) * kSpriteSize + (x - centerX + kSpriteHalf);
                std::uint32_t& pixel = pixels_[static_cast<std::size_t>(y * Game::kStageWidth + x)];
                pixel = Blend(pixel, color, sprite_[static_cast<std::size_t>(spriteIndex)]);
            }
        }
    }

    // alphaが0ならfrom、256ならto
    static std::uint32_t Blend(std::uint32_t from, std::uint32_t to, std::uint32_t alpha)
    {
        const std::uint32_t redBlue = ((from & 0xFF00FF) * (256 - alpha) + (to & 0xFF00FF) * alpha) >> 8;
        const std::uint32_t green = ((from & 0x00FF00) * (256 - alpha) + (to & 0x00FF00) * alpha) >> 8;
        return 0xFF000000 | (redBlue & 0xFF00FF) | (green & 0x00FF00);
    }

    std::vector<std::uint32_t> pixels_ =
        std::vector<std::uint32_t>(static_cast<std::size_t>(Game::kStageWidth) * Game::kStageHeight);
    std::array<std::uint32_t, static_cast<std::size_t>(kSpriteSize) * kSpriteSize> sprite_{};
};
