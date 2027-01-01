// プロファイラのサンプル (Win32 + Direct2D)
//
// 左側: たくさんの敵がぶつかり合うゲーム画面。Spaceキーで敵が一斉に出現する。
// 右側: 直近のフレーム時間のグラフ、遅かったフレームの内訳、区間ごとの集計。
//
// ScopeTimer.h : 1つの区間の経過時間を計測するタイマー
// Profiler.h   : 1フレーム分の計測結果と、その履歴
// Game.h       : 計測される側の処理（更新と物理）
// SceneImage.h : 計測される側の処理（描画準備）
// Canvas.h     : Direct2Dを使う描画の補助

#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <memory>
#include <string>

#include "Canvas.h"
#include "Game.h"
#include "Profiler.h"
#include "SceneImage.h"

#pragma comment(lib, "dwmapi.lib")

using Game::BroadPhaseType;

namespace
{
    // 画面はこの大きさを基準に設計し、ウィンドウサイズに合わせて拡大縮小する
    constexpr float kCanvasWidth = 1280.0f;
    constexpr float kCanvasHeight = 720.0f;

    // 左側のステージ
    constexpr float kFieldLeft = 40.0f;
    constexpr float kFieldTop = 104.0f;
    constexpr float kFieldFooter = 36.0f; // ステージの下の説明欄

    // 右側のパネル
    constexpr float kPanelLeft = 580.0f;
    constexpr float kPanelWidth = 660.0f;
    constexpr float kPanelRight = kPanelLeft + kPanelWidth;
    constexpr float kGraphTop = kFieldTop;
    constexpr float kGraphHeight = 186.0f;
    constexpr float kTimelineTop = kGraphTop + kGraphHeight + 10.0f;
    constexpr float kTimelineHeight = 138.0f;
    constexpr float kTableTop = kTimelineTop + kTimelineHeight + 10.0f;
    constexpr float kTableHeight = kFieldTop + Game::kStageHeight + kFieldFooter - kTableTop;

    constexpr std::size_t kWaveStep = 500;
    constexpr std::size_t kMinWave = 500;
    constexpr std::size_t kMaxWave = 4000;
    constexpr std::size_t kDefaultWave = 3000;

    constexpr Color kBackgroundColor = Rgb(24, 27, 36);
    constexpr Color kTextColor = Rgb(235, 238, 245);
    constexpr Color kSubTextColor = Rgb(160, 168, 185);
    constexpr Color kPanelColor = Rgb(36, 41, 54);
    constexpr Color kNodeColor = Rgb(50, 57, 74);
    constexpr Color kWhite = Rgb(255, 255, 255);
    constexpr Color kBlue = Rgb(84, 190, 255);
    constexpr Color kGreen = Rgb(120, 220, 130);
    constexpr Color kYellow = Rgb(255, 214, 92);
    constexpr Color kRed = Rgb(255, 122, 105);

    // 区間の表示方法。並び順は表の行の順番。
    struct SectionStyle
    {
        Section section;
        const wchar_t* name;
        int depth; // 入れ子の深さ
        Color color;
    };

    const std::array<SectionStyle, kSectionCount> kSections = { {
        { Section::Frame, L"フレーム全体", 0, Rgb(128, 138, 162) },
        { Section::Update, L"更新", 1, kBlue },
        { Section::Physics, L"物理", 1, kYellow },
        { Section::BroadPhase, L"候補の抽出", 2, Rgb(255, 170, 90) },
        { Section::NarrowPhase, L"詳細な判定", 2, Rgb(244, 143, 190) },
        { Section::Response, L"応答", 2, Rgb(186, 156, 255) },
        { Section::RenderPrep, L"描画準備", 1, kGreen },
    } };

    // ------------------------------------------------------------
    // アプリの状態
    // ------------------------------------------------------------
    bool g_paused = false;
    std::size_t g_selected = 0; // 一時停止中に選んでいるフレーム
    std::size_t g_waveSize = kDefaultWave;
    BroadPhaseType g_broadPhase = BroadPhaseType::Grid;
    unsigned g_frameNumber = 0;
    std::unique_ptr<Game::World> g_world;
    std::unique_ptr<SceneImage> g_scene;
    std::unique_ptr<ProfileHistory> g_history;
    Canvas g_canvas(kCanvasWidth, kCanvasHeight);

    // 実際に画面が更新された回数から求めたFPS
    int g_fpsFrames = 0;
    float g_fpsTime = 0.0f;
    float g_fps = 0.0f;

    void Restart()
    {
        g_paused = false;
        g_frameNumber = 0;
        g_world = std::make_unique<Game::World>();
        g_scene = std::make_unique<SceneImage>();
        g_history = std::make_unique<ProfileHistory>();
    }

    // ゲームの処理を1フレーム分進めながら計測する
    void RunFrame(float deltaTime)
    {
        FrameRecord record;
        record.number = ++g_frameNumber;
        {
            const ProfileScope frameScope(record, Section::Frame);
            g_world->Update(deltaTime, g_broadPhase, record);
            {
                const ProfileScope scope(record, Section::RenderPrep);
                g_scene->Render(g_world->GetEnemies());
            }
        }
        g_history->Push(record); // 計測が終わってから記録する
    }

    void CountFps(float deltaTime)
    {
        ++g_fpsFrames;
        g_fpsTime += deltaTime;
        if (g_fpsTime >= 0.25f)
        {
            g_fps = static_cast<float>(g_fpsFrames) / g_fpsTime;
            g_fpsFrames = 0;
            g_fpsTime = 0.0f;
        }
    }

    void Pause()
    {
        if (!g_paused && g_history->Size() > 0)
        {
            g_paused = true;
            g_selected = g_history->FindSlowest();
        }
    }

    void OnKeyDown(HWND hwnd, WPARAM key, bool isRepeat)
    {
        // 一時停止していなければ止めて、調べるフレームを1つずつ動かす
        if (key == VK_LEFT || key == VK_RIGHT)
        {
            Pause();
            if (key == VK_LEFT && g_selected > 0)
            {
                --g_selected;
            }
            else if (key == VK_RIGHT && g_selected + 1 < g_history->Size())
            {
                ++g_selected;
            }
            return;
        }
        if (isRepeat)
        {
            return;
        }
        switch (key)
        {
        case VK_SPACE:
            if (!g_paused)
            {
                g_world->RequestWave(g_waveSize);
            }
            break;
        case VK_UP:   g_waveSize = std::min(g_waveSize + kWaveStep, kMaxWave); break;
        case VK_DOWN: g_waveSize = std::max(g_waveSize - kWaveStep, kMinWave); break;
        case '1': g_broadPhase = BroadPhaseType::Grid; break;
        case '2': g_broadPhase = BroadPhaseType::BruteForce; break;
        case 'P':
            if (g_paused)
            {
                g_paused = false;
            }
            else
            {
                Pause();
            }
            break;
        case 'R': Restart(); break;
        case VK_ESCAPE: DestroyWindow(hwnd); break;
        }
    }

    // ------------------------------------------------------------
    // 描画の補助
    // ------------------------------------------------------------
    void DrawPanel(Canvas& g, float top, float height, const std::wstring& title)
    {
        g.FillRect(kPanelColor, Rect(kPanelLeft, top, kPanelWidth, height));
        g.DrawText(title, kPanelLeft + 14.0f, top + 7.0f, 18.0f, kTextColor, Align::Left, true);
    }

    // 1234567 → 1,234,567
    std::wstring WithCommas(std::size_t value)
    {
        std::wstring text = std::to_wstring(value);
        for (std::size_t i = text.size(); i > 3; i -= 3)
        {
            text.insert(i - 3, L",");
        }
        return text;
    }

    // ------------------------------------------------------------
    // ゲーム画面
    // ------------------------------------------------------------
    void DrawField(Canvas& g)
    {
        g.DrawImage(g_scene->GetPixels(), Game::kStageWidth, Game::kStageHeight,
            Rect(kFieldLeft, kFieldTop, static_cast<float>(Game::kStageWidth), static_cast<float>(Game::kStageHeight)));

        const float footerTop = kFieldTop + Game::kStageHeight;
        g.FillRect(kNodeColor, Rect(kFieldLeft, footerTop, Game::kStageWidth, kFieldFooter));
        g.DrawText(g_broadPhase == BroadPhaseType::Grid ? L"候補の抽出: マス目" : L"候補の抽出: 総当たり",
            kFieldLeft + 14.0f, footerTop + 7.0f, 16.0f, g_broadPhase == BroadPhaseType::Grid ? kGreen : kRed);
        g.DrawText(std::format(L"敵 {}体　　次に出現 {}体", WithCommas(g_world->GetEnemies().size()), WithCommas(g_waveSize)),
            kFieldLeft + Game::kStageWidth - 14.0f, footerTop + 7.0f, 16.0f, kTextColor, Align::Right);
    }

    // ------------------------------------------------------------
    // フレーム時間のグラフ
    // ------------------------------------------------------------
    // グラフの上端のミリ秒
    double GetGraphRange()
    {
        const double maxMs = g_history->Max(Section::Frame);
        double range = 25.0;
        while (range < maxMs)
        {
            range *= 2.0;
        }
        return range;
    }

    void DrawGraph(Canvas& g, std::size_t selected)
    {
        constexpr float kBarWidth = 3.0f;
        constexpr float kLeft = kPanelLeft + 46.0f;
        constexpr float kWidth = kBarWidth * ProfileHistory::kCapacity;
        constexpr float kTop = kGraphTop + 40.0f;
        constexpr float kHeight = kGraphHeight - 54.0f;
        constexpr float kBottom = kTop + kHeight;

        DrawPanel(g, kGraphTop, kGraphHeight, L"フレーム時間");
        g.DrawText(std::format(L"平均 {:.2f} ms　最大 {:.2f} ms", g_history->Average(Section::Frame), g_history->Max(Section::Frame)),
            kPanelRight - 14.0f, kGraphTop + 9.0f, 15.0f, kSubTextColor, Align::Right);

        float legendX = kPanelLeft + 134.0f;
        for (const SectionStyle& style : kSections)
        {
            if (style.depth == 1)
            {
                g.FillRect(style.color, Rect(legendX, kGraphTop + 14.0f, 11.0f, 11.0f));
                g.DrawText(style.name, legendX + 16.0f, kGraphTop + 9.0f, 15.0f, kTextColor);
                legendX += style.section == Section::RenderPrep ? 0.0f : 62.0f;
            }
        }

        const double range = GetGraphRange();
        const auto toHeight = [range](double ms) { return static_cast<float>(ms / range) * kHeight; };

        g.FillRect(kBackgroundColor, Rect(kLeft, kTop, kWidth, kHeight));
        for (std::size_t i = 0; i < g_history->Size(); ++i)
        {
            const FrameRecord& record = g_history->At(i);
            const float x = kLeft + static_cast<float>(ProfileHistory::kCapacity - g_history->Size() + i) * kBarWidth;
            if (i == selected)
            {
                g.FillRect(Rgb(86, 96, 122), Rect(x - 1.0f, kTop, kBarWidth + 2.0f, kHeight));
            }

            // 更新、物理、描画準備を下から積み上げる
            float y = kBottom;
            for (const SectionStyle& style : kSections)
            {
                if (style.depth == 1)
                {
                    const float height = toHeight(record[style.section].elapsedMs);
                    y -= height;
                    g.FillRect(style.color, Rect(x, y, kBarWidth, height));
                }
            }
            if (i == selected)
            {
                g.FillRect(kWhite, Rect(x - 2.0f, kBottom + 3.0f, kBarWidth + 4.0f, 6.0f)); // 選んだフレームの目印
            }
        }

        // 60 FPSの目安の線
        const float budgetY = kBottom - toHeight(kFrameBudgetMs);
        g.DrawLine(kRed, kLeft, budgetY, kLeft + kWidth, budgetY, 1.5f);
        g.DrawText(L"16.67 ms（60 FPSの目安）", kLeft + 6.0f, budgetY - 19.0f, 13.0f, kRed);

        g.DrawText(std::format(L"{:.0f}", range), kLeft - 6.0f, kTop - 6.0f, 13.0f, kSubTextColor, Align::Right);
        g.DrawText(L"0 ms", kLeft - 6.0f, kBottom - 11.0f, 13.0f, kSubTextColor, Align::Right);
    }

    // ------------------------------------------------------------
    // 1フレームの内訳
    // ------------------------------------------------------------
    // 横軸は時間。上の段の区間の中に、下の段の区間が入っている。
    void DrawTimeline(Canvas& g, const FrameRecord& record)
    {
        constexpr float kLeft = kPanelLeft + 14.0f;
        constexpr float kWidth = kPanelWidth - 28.0f;
        constexpr float kTop = kTimelineTop + 38.0f;
        constexpr float kRowHeight = 30.0f;

        const double frameMs = record[Section::Frame].elapsedMs;
        DrawPanel(g, kTimelineTop, kTimelineHeight,
            std::format(L"{}（{}番）", g_paused ? L"選んだフレーム" : L"一番遅いフレーム", record.number));
        g.DrawText(std::format(L"敵 {}体　候補 {}組　接触 {}組", WithCommas(record.enemyCount),
            WithCommas(record.candidateCount), WithCommas(record.contactCount)),
            kPanelRight - 14.0f, kTimelineTop + 9.0f, 15.0f, kSubTextColor, Align::Right);

        const double range = std::max(frameMs, kFrameBudgetMs) * 1.02;
        const auto toWidth = [range](double ms) { return static_cast<float>(ms / range) * kWidth; };

        g.FillRect(kBackgroundColor, Rect(kLeft, kTop, kWidth, kRowHeight * 3.0f));
        for (const SectionStyle& style : kSections)
        {
            const FrameRecord::Sample& sample = record[style.section];
            const Rect rect(kLeft + toWidth(sample.startMs), kTop + static_cast<float>(style.depth) * kRowHeight + 1.0f,
                std::max(toWidth(sample.elapsedMs), 1.0f), kRowHeight - 2.0f);
            g.FillRect(style.color, rect);

            // 幅が足りない区間の名前は省く。時間は下の表で確認できる。
            if (rect.width > 160.0f)
            {
                g.DrawText(std::format(L"{} {:.2f} ms", style.name, sample.elapsedMs), rect.x + 6.0f, rect.y + 4.0f, 15.0f,
                    kBackgroundColor, Align::Left, true);
            }
        }

        const float budgetX = kLeft + toWidth(kFrameBudgetMs);
        g.DrawLine(kRed, budgetX, kTop - 4.0f, budgetX, kTop + kRowHeight * 3.0f + 4.0f, 1.5f);
    }

    // ------------------------------------------------------------
    // 区間ごとの集計
    // ------------------------------------------------------------
    void DrawTable(Canvas& g, const FrameRecord& record)
    {
        constexpr float kRowHeight = 19.5f;
        constexpr float kSelectedX = kPanelLeft + 330.0f;
        constexpr float kAverageX = kPanelLeft + 490.0f;
        constexpr float kMaxX = kPanelRight - 14.0f;

        DrawPanel(g, kTableTop, kTableHeight, L"区間ごとの時間 (ms)");
        g.DrawText(g_paused ? L"選んだフレーム" : L"一番遅いフレーム", kSelectedX, kTableTop + 9.0f, 15.0f, kSubTextColor, Align::Right);
        g.DrawText(L"平均", kAverageX, kTableTop + 9.0f, 15.0f, kSubTextColor, Align::Right);
        g.DrawText(L"最大", kMaxX, kTableTop + 9.0f, 15.0f, kSubTextColor, Align::Right);

        float y = kTableTop + 33.0f;
        for (const SectionStyle& style : kSections)
        {
            const float x = kPanelLeft + 14.0f + static_cast<float>(style.depth) * 20.0f;
            const double ms = record[style.section].elapsedMs;
            g.FillRect(style.color, Rect(x, y + 5.0f, 11.0f, 11.0f));
            g.DrawText(style.name, x + 18.0f, y, 15.0f, kTextColor);
            g.DrawText(std::format(L"{:.3f}", ms), kSelectedX, y, 15.0f, ms > kFrameBudgetMs ? kRed : kTextColor,
                Align::Right, true);
            g.DrawText(std::format(L"{:.3f}", g_history->Average(style.section)), kAverageX, y, 15.0f, kTextColor, Align::Right);
            g.DrawText(std::format(L"{:.3f}", g_history->Max(style.section)), kMaxX, y, 15.0f, kTextColor, Align::Right);
            y += kRowHeight;
        }
    }

    // ------------------------------------------------------------
    // 画面全体
    // ------------------------------------------------------------
    void DrawScene(Canvas& g)
    {
        g.DrawText(L"プロファイラのサンプル", 40.0f, 18.0f, 30.0f, kTextColor, Align::Left, true);
        g.DrawText(L"ゲームの処理を区間ごとに計測し、遅いフレームで何に時間がかかったかを調べます。", 40.0f, 62.0f, 17.0f, kSubTextColor);
        g.DrawText(g_paused ? std::wstring(L"[一時停止中]") : std::format(L"{:.0f} FPS", g_fps),
            1240.0f, 58.0f, 22.0f, kYellow, Align::Right, true);

        DrawField(g);
        if (g_history->Size() > 0)
        {
            const std::size_t selected = g_paused ? g_selected : g_history->FindSlowest();
            const FrameRecord& record = g_history->At(selected);
            DrawGraph(g, selected);
            DrawTimeline(g, record);
            DrawTable(g, record);
        }

        g.DrawText(L"Space: 敵が一斉に出現　　↑ ↓: 出現する数　　1: マス目で候補を絞る　　2: 総当たり　　P: 一時停止 / 再開",
            40.0f, 662.0f, 16.0f, kSubTextColor);
        g.DrawText(L"← →: 止めて、調べるフレームを選ぶ　　R: 最初から　　Esc: 終了", 40.0f, 686.0f, 16.0f, kSubTextColor);
    }

    void OnPaint(HWND hwnd)
    {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        if (g_canvas.Begin(hwnd, kBackgroundColor))
        {
            DrawScene(g_canvas);
            g_canvas.End();
        }
        EndPaint(hwnd, &ps);
    }

    // ------------------------------------------------------------
    // ウィンドウ
    // ------------------------------------------------------------
    LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_KEYDOWN:
            OnKeyDown(hwnd, wParam, (HIWORD(lParam) & KF_REPEAT) != 0);
            return 0;
        case WM_PAINT:
            OnPaint(hwnd);
            return 0;
        case WM_ERASEBKGND:
            return 1; // 背景もDirect2Dで描くので消去しない
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    HWND CreateMainWindow(HINSTANCE instance)
    {
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"ProfilerSampleWindow";
        if (!RegisterClassExW(&wc))
        {
            return nullptr;
        }

        // 描画領域が1280x720 (画面の拡大率を考慮) になるウィンドウサイズを求める
        const UINT dpi = GetDpiForSystem();
        RECT rect = { 0, 0,
            MulDiv(static_cast<int>(kCanvasWidth), dpi, 96),
            MulDiv(static_cast<int>(kCanvasHeight), dpi, 96) };
        AdjustWindowRectExForDpi(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);

        return CreateWindowExW(0, wc.lpszClassName, L"プロファイラのサンプル", WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
            nullptr, nullptr, instance, nullptr);
    }

    int RunMainLoop(HWND hwnd)
    {
        using Clock = std::chrono::steady_clock;
        auto previousTime = Clock::now();

        while (true)
        {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                if (msg.message == WM_QUIT)
                {
                    return static_cast<int>(msg.wParam);
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }

            // 前のフレームからの経過秒数
            const auto currentTime = Clock::now();
            const float deltaTime = std::chrono::duration<float>(currentTime - previousTime).count();
            previousTime = currentTime;
            CountFps(deltaTime);

            if (!g_paused)
            {
                // 長く止まったときに敵が飛ばないよう、上限を設ける
                RunFrame(std::min(deltaTime, 0.05f));
            }

            // 計測結果の表示は、計測する区間の外で行う
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);

            // 画面の更新タイミングまで待つ。更新が速い画面では、約60 FPSになるまで続けて待つ。
            do
            {
                if (FAILED(DwmFlush()))
                {
                    Sleep(1);
                }
            } while (std::chrono::duration<double, std::milli>(Clock::now() - currentTime).count() < kFrameBudgetMs * 0.8);
        }
    }
}

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int showCommand)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    if (!g_canvas.Initialize())
    {
        return 1;
    }

    Restart();

    int result = 1;
    if (const HWND hwnd = CreateMainWindow(instance))
    {
        ShowWindow(hwnd, showCommand);
        result = RunMainLoop(hwnd);
    }

    return result;
}
