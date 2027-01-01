# プロファイラのサンプル

![プロファイラ](docs/profiler-eyecatch.png)

ゲームの処理を区間ごとに計測し、遅いフレームで何に時間がかかったかを画面で確認できるC++のサンプルプログラムです。敵を一斉に出現させると、そのフレームだけ処理時間が跳ね上がり、内訳がグラフに表示されます。

解説記事: [ゲームプログラミングにおけるプロファイラとは？ C++でフレーム時間を計測する](https://massie0414.com/index.php/game_production/game-programming/17983/)

![敵が一斉に出現した直後の画面](docs/screenshot-spike.png)

実行中の動画: [docs/profiler-sample-demo.mp4](docs/profiler-sample-demo.mp4)（約24秒、音声なし）

## 必要な環境

- Windows 10 / 11 (x64)
- Visual Studio 2026（「C++ によるデスクトップ開発」ワークロード、ツールセット v145）

描画にはWindows標準のDirect2DとDirectWriteを使っているため、外部ライブラリは不要です。

## 実行方法

1. `ProfilerSample.sln` をVisual Studio 2026で開く
2. ツールバーの構成を `Release` にする
3. Ctrl+F5キーで実行する

`Debug` でも動きますが、最適化されないため、計測される時間は `Release` より長くなります。

## 操作

| 操作 | 動作 |
|---|---|
| Space | 敵を一斉に出現させる |
| ↑ / ↓ | 一度に出現する数を変える（500～4000体） |
| 1 | 衝突候補をマス目で絞り込む |
| 2 | 衝突候補を総当たりにする |
| P | 一時停止 / 再開 |
| ← / → | 一時停止して、調べるフレームを選ぶ |
| R | 最初から |
| Esc | 終了 |

## 画面の見方

| 場所 | 内容 |
|---|---|
| 左側 | ゲーム画面。青は最初からいる敵、赤は一斉に出現した敵（4秒で消える） |
| フレーム時間 | 直近200フレームの処理時間。赤い線は60 FPSの目安の16.67 ms |
| 一番遅いフレーム | 直近200フレームで一番遅かったフレームの内訳。横の長さが時間を表し、下の段は上の段の中の区間 |
| 区間ごとの時間 | 一番遅いフレームの時間と、直近200フレームの平均と最大 |

一時停止中は、「一番遅いフレーム」の代わりに、←→キーで選んだフレームを表示します。

計測しているのは、ゲームの更新、物理、描画準備です。右側のグラフや表の描画と、画面の更新を待つ時間は含みません。

## 計測の仕組み

`ScopeTimer.h` は、記事に載せている `ScopeTimer` と同じ実装です。生成してからスコープを抜けるまでの時間を、`std::chrono::steady_clock` で計測します。

`Profiler.h` の `ProfileScope` は、`ScopeTimer` に区間の開始位置の記録を加えたものです。計測したい処理を波かっこで囲み、先頭に1行書きます。

```cpp
{
    const ProfileScope physicsScope(record, Section::Physics);
    {
        const ProfileScope scope(record, Section::BroadPhase);
        // 衝突候補の抽出
    }
    {
        const ProfileScope scope(record, Section::NarrowPhase);
        // 詳細な衝突判定
    }
    {
        const ProfileScope scope(record, Section::Response);
        // 衝突後の応答
    }
}
```

区間を入れ子にすると、物理の中のどの処理に時間がかかったかまで分かります。

## 遅いフレームを調べる

### 敵が一斉に出現したフレーム

Spaceキーを押すと、狭い範囲に敵がまとめて出現します。敵が密集すると衝突候補の組が急に増えるため、物理の時間が跳ね上がります。敵が散らばると候補が減り、時間も元に戻っていきます。

直近200フレームの平均は小さいままなので、平均だけを見ていると、この1フレームには気づけません。

### 候補の抽出方法による違い

2キーで総当たりにすると、すべての敵の組み合わせが衝突候補になります。敵が散らばっても候補の数は減らないため、敵がいる間はずっと遅いままです。1キーでマス目に戻すと、すぐに速くなります。

![総当たりからマス目に切り替えた直後の画面](docs/screenshot-bruteforce.png)

## ファイル構成

| ファイル | 内容 |
|---|---|
| `ProfilerSample.sln` | ソリューション |
| `ProfilerSample/ScopeTimer.h` | 1つの区間の経過時間を計測するタイマー |
| `ProfilerSample/Profiler.h` | 1フレーム分の計測結果と、直近200フレームの履歴 |
| `ProfilerSample/Game.h` | 計測される側の処理（更新と物理） |
| `ProfilerSample/SceneImage.h` | 計測される側の処理（描画準備） |
| `ProfilerSample/Canvas.h` | Direct2Dを使う描画の補助 |
| `ProfilerSample/main.cpp` | ウィンドウ、操作、グラフや表の表示 |
| `docs/` | スクリーンショット、実行中の動画、アイキャッチ画像 |
