# UI redesign checklist — 2026-09-19

`ui_fix_design.md` に対する実装確認。3D、美術アセット、描画性能の変更は対象外。

## 実装済み

- [x] 下端を横断する上下2段バーへ統合。上段は操作・建設、下段は都市状態。
- [x] 1080p基準の主要ボタンを40×40px化。
- [x] 隣接カテゴリのアイコン色を分け、黒2pxのぼかしなし一方向影を適用。
- [x] 上段左に俯瞰とカメラ入口を配置。Camera内へ中心復帰、Photo、Hi-Resを統合。
- [x] 建設順を道路／ゾーニング／鉄道・公共交通／電力／水道／消防／警察／医療／教育／公園／地形／その他へflatten。
- [x] 消防・警察・医療・教育はマイルストーン解禁までdisabled。架空機能は表示しない。
- [x] 虫眼鏡と区切り線を非表示。Inspectの互換DOM IDだけ保持。
- [x] 上段右へ情報ビュー、財政、運行、グラフを分離。
- [x] 下段需要はラベルを表示せず4色バー化。Officeは紫。クリックでグラフ内の需要履歴を直接開く。
- [x] 下段を速度→都市年月・時刻・昼夜→都市名→人口と月次差分→資金と月次収支→City Feedの順に配置。
- [x] 人口、資金、収支をクリックすると各グラフを直接開く。
- [x] City Feed tickerはcrucialを除外。crucialは既存通知経路を維持し、tickerクリックでFeedを開く。
- [x] 旧独立FeedボタンとCab入口を非表示。Props・撤去は「その他」から既存featureへ遷移。
- [x] 月次人口差分、需要、資金・収支、PC時計と独立した都市昼夜時計をJA/EN tooltipで説明。
- [x] 1280px以下はカテゴリ列を横スクロールし、状態行を圧縮するresponsive規則を追加。

## 自動確認

- `npx tsc --noEmit`: pass
- `node --check workplace/legacy/app.js`: pass
- `npm run check`: 22 files / 108 tests pass（進捗・locale・入力・新バーを含む）
- `npm run build`: Vite production build pass
- 必須 `build.bat build` / `web-ui-release`: pass。staged UI検証は74 semantic icons、参照26、SVG/XML runtimeなし。
- `verify_hud_layout.cjs`: JA/EN、1920×1080、1280×720（DPR 1 / 1.5）、853×480（DPR 1.5）、3 densityで2段配置・必須要素の画面内表示・上段3群の非重複を確認。証跡 `out/experience_4_7_ui_layout_v2/`。
- 新規 `verify_ui_interactions.cjs`: staged UIでJA/ENとも全12カテゴリ、俯瞰、Camera/Photo/Hi-Res、財政/運行/グラフ、需要/人口/資金/収支の直接グラフ、Feed記事遷移を実クリック確認。重大記事はtickerから除外し通知に残す。pageerror 0。証跡 `out/experience_4_7_ui_interactions_final/`。
- 実WebViewのStandard/Normal通し操作: 35 UI操作・11 worldクリック、2駅/車庫/1系統開業・チュートリアル完了・最終保存まで成功。`out/experience_4_7_course_normal_04/`。
- Playwrightはモックnative snapshot/bridgeでDOMと送信契約を調べる。これだけで実ネイティブ操作の成功としない。実WebView経路は上記通し試験とCTestで別検証する。

## 統合済み・残る受入

- [x] `runtime.js` の進捗4引数、locale、Feed hooksを統合。Feed一覧の絞り込みで下段tickerが消えないよう独立化。
- [x] tutorial targetを電力・水道・消防の直接カテゴリへ更新。旧非表示Inspectボタンではなく世界/トレイを案内。
- [x] 旧3列CSSが残って2段が横並びになる問題を修正。853pxでも都市名とFeed入口を保持。
- [x] サービスアイコンを電力/水道/炎/盾/医療/教育の意味に対応させた。
- [ ] 人によるWindows150%倍率での任意操作、最小PC、初見理解度。DPR模擬・プログラムクリックだけでは合格にしない。

## 既存検証スクリプトとの整合

### `scripts/verify_hud_layout.cjs`

旧DOM前提を新バーへ更新済み。上下2段の実座標、俯瞰/Camera/都市名/Feedの境界、上段3群の非重複も検査し、「ボタンがあるだけ」で通らないようにした。狭い画面の建設列は横スクロールを許可する。

### `scripts/run_ui_soak.ps1`

PowerShell自体はDOM非依存だが、呼び出すC++のcourse/facility自己試験には旧カテゴリ前提があったため更新済み。非同期WebMessageの選択反映待ち、見えるCloseボタン、テスト中の固定world cursorも修正した。試験は通常配置判定・費用・工期を迂回しない。実行中に共有exeをビルドしない。
