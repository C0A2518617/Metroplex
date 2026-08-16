# Instruction — Tabler Icons UI Icon System

Metroplex のUIを、文字中心の仮UIから、都市シミュレーションゲームとして直感的に認識できるアイコン中心UIへ移行する。

本タスクでは **Tabler Icons を Metroplex の標準UIアイコンセットとして正式導入**する。

単にSVGファイルをコピーして終わりにしてはならない。

**SVG収集 → ライセンス管理 → 必要アイコン選定 → ビルド時変換 → Runtime Asset化 → 描画 → UIへの適用 → 選択状態 → Tooltip → フォールバック → テスト**

までを一つの完成したシステムとして実装すること。

---

## 1. Tabler Iconsを正式採用する

Tabler Icons の公式リポジトリから必要なSVGアイコンを取得する。

第三者アセットなので、必ず以下を確認すること。

* 正式なライセンス
* attribution要件
* 再配布条件
* 商用ゲームへの組み込み条件

ライセンス文書をリポジトリ内の適切な第三者ライセンス領域へ保存する。

`THIRD_PARTY.md` にも、

* Tabler Icons
* 使用目的
* upstream
* license
* Metroplex内での格納場所

を記録する。

ライセンス情報を消した状態でSVGだけコピーしてはならない。

---

## 2. 全6,000個をRuntimeへ持ち込まない

Tabler Icons全体をゲーム起動時にロードしてはならない。

Metroplexで実際に必要なアイコンだけをmanifestで管理する。

例えば：

```text
ui/icons/icon_manifest.*
```

のような単一の定義元を用意する。

最低限、以下のカテゴリーをカバーする。

### Core UI

* Settings
* Save
* Load
* Pause
* Play
* Fast Forward
* Close
* Back
* Search
* Help
* Information
* Warning
* Confirm

### Construction

* Roads
* Rail
* Metro
* Bus
* Bulldozer
* Terrain
* Water
* Zoning
* Buildings

### Zoning

* Residential
* Commercial
* Industrial
* Office

### Civic

* Police
* Fire
* Healthcare
* Education
* Garbage
* Electricity
* Water / Sewage

### City Management

* Budget
* Tax
* Debt
* Population
* Employment
* Demand
* Statistics
* District
* Ordinance

### Environment

* Temperature
* Weather
* Time
* Pollution
* Noise
* Trees / Nature

### Transport

* Train
* Station
* Bus
* Route
* Stop
* Depot
* Passenger
* Capacity
* Speed

### Information Views

* Traffic
* Land Value
* Population
* Employment
* Pollution
* Noise
* Services
* Transit
* Demand

Tablerに完全一致する概念がない場合は、最も意味的に近いものを使用する。

無理に意味不明なアイコンを割り当てない。

---

## 3. Metroplex Icon IDを作る

ゲームコードがTabler固有のファイル名へ直接依存しないようにする。

例えば：

```cpp
enum class UiIcon {
    Settings,
    Save,
    Roads,
    Rail,
    Residential,
    Commercial,
    Industrial,
    Office,
    Police,
    Fire,
    Healthcare,
    Education,
    Budget,
    Debt,
    Population,
    Traffic,
    Bulldozer,
    ...
};
```

のようなMetroplex側のSemantic IDを設ける。

UIコードは、

```cpp
DrawIcon(UiIcon::Rail);
```

のように使用できること。

以下のようなコードをUI全体へ散乱させてはならない。

```cpp
LoadSvg("assets/tabler/train.svg");
```

Tablerから将来別アイコンセットへ変更してもUIコードを書き換えなくて済む構造にする。

---

## 4. SVGをRuntimeで直接解析しない

Metroplexには既にAsset Compilerの基盤が存在する。

これを利用または拡張し、

```text
Tabler SVG
      ↓
Metroplex Asset Compiler
      ↓
compiled UI icon asset
      ↓
Runtime
```

というパイプラインを構築する。

ゲーム起動時に大量のSVG XMLを解析する設計は禁止する。

SVGは開発時アセットとし、RuntimeではMetroplex用にコンパイル済みの形式を使用する。

---

## 5. Icon Atlasを検討・実装する

数十〜数百個の小さいUIアイコンについて、1アイコン=1 texture / resource / descriptorにならないようにする。

可能であればビルド時にRasterizeして、

```text
UI Icon Atlas
+ metadata
```

へ変換する。

metadataには最低限、

```text
UiIcon ID
atlas page
UV rect
pixel dimensions
```

を保持する。

例えば、

```text
assets/ui/icons/
    metroplex_ui_icons.masset
    metroplex_ui_icons_atlas.*
```

のようなRuntime Assetへまとめる。

DX12側では可能な限り少数のTexture Resource / Descriptorから描画できること。

---

## 6. 解像度とDPI

UIスケール変更やHigh DPI環境でアイコンが汚くならないこと。

少なくとも通常のUIで必要となる、

* 16 px
* 20 px
* 24 px
* 32 px
* 48 px

程度の表示を考慮する。

単純な低解像度bitmapの無理な拡大は禁止。

SVGから十分な解像度でRasterizeするか、適切なmulti-resolution atlas方式を採用する。

---

## 7. Metroplex Icon Style Guide

Metroplexの標準アイコンはTablerのvisual languageに合わせる。

基本：

* 24×24 viewBox
* 約2px stroke
* rounded line cap
* rounded line join
* monochrome
* UI側から色を指定可能

Metroplex専用アイコンを将来自作するときも、この規格に合わせる。

専用アイコン用ディレクトリも用意する。

例：

```text
assets_source/ui/icons/custom/
```

Tabler由来とMetroplex独自アイコンを明確に区別する。

---

## 8. Outline / Active State

通常状態と選択状態を明確に区別する。

基本ルール：

```text
Normal
    outline icon
    neutral foreground

Hover
    outline icon
    brighter foreground
    subtle background

Selected / Active
    filled icon または強調されたicon
    accent color
    selected background

Disabled
    reduced opacity
```

ただしFilled版が存在しないアイコンのためにUIロジックを複雑化しすぎないこと。

Filled版が存在しない場合は、

* accent foreground
* selected background

だけでも選択状態が十分判別できるようにする。

---

## 9. Tooltip

アイコン化によって機能が分からなくなる問題を防ぐ。

主要な操作ボタンにはhover tooltipを実装する。

例：

```text
[road icon]
Roads

[train icon]
Rail

$ icon
Budget

factory icon
Industrial Zoning
```

Tooltipは即時表示ではなく、短いhover delayを持たせてもよい。

アイコンと同じ文字を常時画面へ大量表示する方式には戻さない。

---

## 10. Bottom Toolbarを実際に置き換える

現在の仮UIで文字だけになっている主要操作を、実際にIcon Systemへ移行する。

最低限：

```text
Overview
Status / Info Views
Tiles
Roads
Zoning
Buildings
Transport
Civic Services
Bulldozer

Budget
Advisor
Transit / Route Map
Statistics
```

を対象とする。

ただし、すべてを同じ重要度で横一列に並べない。

カテゴリー階層を維持する。

例：

```text
ROAD
 └ Roads

ZONING
 ├ Residential
 ├ Commercial
 ├ Industrial
 └ Office

TRANSPORT
 ├ Rail
 ├ Bus
 ├ Station
 └ Route

SERVICES
 ├ Police
 ├ Fire
 ├ Healthcare
 ├ Education
 └ Garbage
```

メインバーはカテゴリーアイコン、詳細ツールは展開されたsub-toolbar / panelに置く。

---

## 11. 文字を完全に排除しない

「アイコンを導入する」ことと「全部アイコンだけにする」ことを混同しない。

以下は文字を残してよい。

* 都市名
* 人口
* Cash
* Temperature
* Time
* 数値
* グラフ
* Window title
* Panel heading
* 詳細設定
* Tooltip

一方、毎回表示する必要のない操作名はアイコン化する。

目的は、

**3D都市を表示するための画面面積を増やすこと**

である。

---

## 12. Accessibility

色だけで状態を区別しない。

Selected状態は、

* background
* brightness
* icon treatment
* border / indicator

など複数の視覚的差異を利用する。

Tooltipによってアイコンの意味も確認できるようにする。

---

## 13. Missing Icon

存在しないUiIconを要求してもクラッシュしてはならない。

Debugでは、

```text
Missing UiIcon: ...
```

をログへ出す。

Releaseではmissing-icon glyphへfallbackする。

紫色の壊れたtextureやnull descriptorを画面へ出してはならない。

---

## 14. Performance

アイコン導入によってUI Draw Callを大量増加させない。

確認すること：

* Texture switch count
* Descriptor usage
* Draw calls
* UI CPU time
* GPU UI time
* atlas memory

通常のMetroplex HUD表示中に、アイコン描画が性能上の主要ボトルネックになってはならない。

---

## 15. Asset Update Tool

Tabler Iconsを将来更新できるようにする。

例えば：

```text
tools/update_ui_icons.py
```

を用意してよい。

このツールはmanifestを読み、

```text
upstream Tabler Icons
        ↓
必要SVG抽出
        ↓
validation
        ↓
assets_source
        ↓
asset compiler
```

までを再現可能にする。

ネットワーク取得が必要な処理と通常ビルドは分離すること。

**通常のゲームビルドがインターネット接続を要求してはならない。**

---

## 16. Documentation

以下を文書化する。

```text
docs/UI_ICONS.md
```

最低限：

* 採用理由
* ライセンス
* Icon ID architecture
* manifest
* SVG → Runtime pipeline
* atlas
* DPI
* active state
* tooltip
* custom icon rule
* 新規アイコン追加方法
* Tabler更新方法

を記載する。

---

# Acceptance Criteria

以下をすべて満たした場合のみ完了とする。

1. Tabler Iconsが正式なthird-party assetとして登録されている。
2. ライセンスが保存されている。
3. Metroplex Semantic `UiIcon` IDが存在する。
4. UIコードがTablerのファイル名へ直接依存しない。
5. 必要アイコンだけがmanifestで管理されている。
6. RuntimeでSVG XMLを解析しない。
7. Asset Compilerまたは同等のoffline pipelineが存在する。
8. DX12上でアイコンが正常描画される。
9. アイコン色をUI状態から変更できる。
10. Normal / Hover / Selected / Disabledが視覚的に区別できる。
11. Tooltipが機能する。
12. Residential / Commercial / Industrial / Officeが区別可能。
13. Roads / Rail / Civic / Budget / Bulldozerなど主要機能がアイコン化される。
14. Missing Iconでクラッシュしない。
15. High DPIで極端にぼやけない。
16. 通常HUDでアイコン描画が重大な性能劣化を起こさない。
17. Debug / Release buildが成功する。
18. 既存テストがすべて成功する。
19. Icon system用テストが追加される。
20. `docs/UI_ICONS.md` と `THIRD_PARTY.md` が更新される。

---

# Visual Goal

目標はWebアプリ風の大量の文字ボタンではない。

**Cities: Skylines系の「3D都市が主役で、画面端に意味の明確な操作アイコンが存在する」UIを目指す。**

プレイヤーが、

```text
道路を作りたい → 道路アイコン
鉄道を作りたい → 鉄道アイコン
住宅を塗りたい → 住宅アイコン
財政を見たい → 予算アイコン
壊したい → ブルドーザー
```

と、文字を読む前に視覚的に操作を判断できること。

一方で、Metroplex固有の複雑なシミュレーション情報については無理に既製アイコンへ押し込まず、Tooltip・文字・Metroplex Custom Iconを使用する。

実装後は実際にMetroplexを起動し、スクリーンショットを取得して、

* アイコンの視認性
* サイズ
* strokeの太さ
* spacing
* hover
* selected
* tooltip
* 3D viewportを圧迫していないか
* 文字ボタンが不必要に残っていないか

をGUIプレイテストすること。

問題があればスクリーンショットを根拠として修正し、**単に「実装した」ではなく実画面で成立した状態まで仕上げること。**
