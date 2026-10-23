# リリース・Steam・サポート（現行）

製品バージョンはリポジトリ根の `VERSION`。ビルド同一性は `scripts/write_build_identity.cmake` → `build_identity.h`。Demo は `METROPLEX_DEMO_BUILD`。フルと Demo は同一セーブコンテナ。プレイヤー向けは `docs/SUPPORT.md`、制約は `docs/KNOWN_ISSUES.md`。

旧 `go_to_release.md` の 25 項目＋CS 表は方針メモだった。実装済みは下記「落としたもの」。未確認ゲートを本ファイルに置く。公開済みの製品約束は `05_STEAMWORKS.md` を併読する。

## パッケージ

```powershell
scripts\package_release.ps1
scripts\release_candidate.ps1
```

出力は `out/Metroplex` のみ。含む: `metroplex.exe`、`shaders/`、`assets/`、`web_ui/`（HTML/JS/CSS/アイコン PNG。ソース SVG 無し）、licenses、`VERSION.txt`、`SUPPORT.md`、`KNOWN_ISSUES.md`。Steam 有効時のみ `steam_api64.dll`。**開発用 `steam_appid.txt` をパッケージに入れない。**

CMake POST_BUILD と `package_release.ps1` は `docs/SUPPORT.md` と `docs/KNOWN_ISSUES.md` をコピーする。

都市ネットワーク・自治体・通信・地区開発の操作ガイドは `docs/city_networks.md`。パッケージには `CITY_NETWORKS.md` として同梱する。通常の建設「通信」、画面の「都市ネットワーク」「自治体・広域連携」、路線管理の「貨物種別を追加」から利用できる。ワールド保存形式は28で、旧形式の都市は1自治体として移行する。

外部ゲート（CTest では代替しない）: 最低 PC での 50K/200K 長時間、150% 表示倍率、初見プレイ。旧 `RELEASE_CHECKLIST.md` の日付付き合格印は今日の証明ではない。

## Steam

任意。`cmake/MetroplexSteam.cmake`:

- `-DMETROPLEX_ENABLE_STEAM=ON -DMETROPLEX_STEAM_SDK_ROOT=<sdk>`
- Windows x64 のみ。SDK はコミットしない
- 開発 WD にだけ `build/.../steam-dev/steam_appid.txt`（`5143900`）

ランタイム `engine/platform/steam/steam_runtime.h`。通常起動はスタンドアロン。`--steam` で初期化。`--steam-probe` はウィンドウ無し。書き込みは `enable_achievement_writes` 後。オーバーレイ専用 API は無い。

実績 API 名の正本は `engine/game/achievement_catalog.h`（append-only）。登録アセットは `docs/steam_achievements/`（`registration.json` は参考。Steamworks 一括インポート形式ではない）。

資格: New Game の Standard のみ。Demo/Sandbox/人口フィクスチャ/診断スイッチは除外。引数は fail-closed（無引数、`--steam`、`--borderless` 以外は提出しない）。セッション v1–6 は ineligible。

テスト: `metroplex_achievement_tests`、`metroplex_steam_runtime_tests`、`metroplex_steam_standalone_tests`。ライブ解除は自動テスト外。

## 残リリース作業

### 駅の見た目レビュー後の追加修正（2026-10-06）

- エレベーター扉・壁の矩形状の繰り返し陰影は AO 診断画像でも再現。固定方向の多重サンプルを角度・半径の分散した配置へ変更し、深度・法線を見た小範囲の平滑化を追加。最大 24 サンプルは維持し、角度の sin/cos は事前計算した。頂点破損や日光の影の修正とは別。
- 夜の床は加算する黄色い面から、床材の色・模様に応じた控えめな照明へ変更。柱・ベンチ・屋根部材には照明位置に基づく弱い反射光を追加。専用の駅 `road_flags` ビット 26 とアルファの照明量を使い、VS で不透明度を 1 に戻す。動的な光源・遮蔽ではなく、長い屋根面の補間には制約がある。
- 発車標を幅 1.60 m、通路側へ 0.60 m の位置に調整。表示は目安時間・行先・番線の 3 列に整理。通常歩行通路からの可読性を実機撮影と実際のカメラ視点からの視線検査で確認した。柱の外側から柱越しに見る場合の遮蔽は残る。接近表示は厚みを減らし、屋根の空いた区画へ移した。
- 自販機は前面に沿った細い筐体と面取り、36 mm の取り出し口の窪みへ変更。印刷された取り出し口に重なっていた灰色の部品を除去し、分割面でも画像の比率を維持した。
- 塗装金属・段鼻のヘアライン金属・床の粗さを分け、点字ブロックの彩度と約 2 mm の凹凸を調整した。
- 売店を駅舎西側につながる地上階の 10×3.5 m の棟へ変更。入口舗装は歩道に接続でき、車道・線路・建物への侵入は通常配置で拒否する。入口エレベーターは沿線方向へ 3.5 m 移動し、上階連絡路を追加。両設備併設時の地上通路を塞がないよう、半径 0.36 m の身体幅、窓の突出、舗装の欠けまで検査・修正した。

最終 `web-ui-release` 全ビルド成功: `out/dev-check/build-20261005T163108Z-4fdde9a3.log`。関連 30/30 テスト成功: `out/station-refinement-20261006/final-tests.log`（配置・保存往復・料金・Anarchy・実形状・動線・表示・素材・アセットプレビューを含む）。モジュール形状は回転・左右・長さ・LOD・併設条件の 270 ケース。全 CTest の再実行ではない。

DX12 の昼夜・設備近景は `out/station-refinement-20261006/` に PNG と撮影スクリプトを保存。最終配置は `13-shop/` と `13-overview/`、表示は `13-platform-aisle/`、照明は `22-platform/`、扉は `13-lift-wide/`。元の隔離保存データは撮影前後の SHA256 が一致し、利用者の既存保存データは変更していない。静止画撮影の FPS を性能合格には用いていない。

保存されたモジュール ID・定義キー・revision は維持するため、旧セーブの設置済み設備も新位置へ反映される。新位置に既存建物がある旧セーブの競合を自動移動・撤去する移行処理は未実装。バックアップを保持し、競合がある都市では手動の配置調整が必要。エレベーターの昇降・乗降と販売機能、Windows 大量生成時の頂点破損は今回解決していない。master 合格判定も保留。

### 駅の近景修正（2026-10-06）

2026-10-05 夜の利用者スクリーンショットに基づき、標準地上駅を中心に以下を変更した。

- 点字ブロックは駅のローカル座標で 60 mm 間隔の点・誘導線と 300 mm の目地を描画。床は遠距離で減衰する不規則な骨材模様、ベンチは面ごとの木目 UV、ホーム・駅舎・増設設備の屋根は波板素材、線路下の灰色土台はコンクリートの表情を追加した。
- 床の光だまりが短い駅の 4 灯配置に固定されていた問題を修正。`shaders/station_lighting.h` を器具生成とシェーダーで共有し、駅長・階段開口・器具の横位置から同じ位置を算出する。床上の簡易照明であり、全設備への動的な影や物理照明ではない。
- 列車案内を最大 2.15 m に縮め、接近表示とともに 90 度回転。回転後も改札側通路の頭上を 2.20 m 以上空ける。エレベーターの LIFT 表示は入口から読める向きへ修正（押し出し立体文字ではなく平面の文字描画）。
- 階段に滑り止めと金属の段鼻を追加。見える面だけで構成し、既存の近景アクセス部 6,000 三角形の上限は維持した。
- オリジナルの自販機前面・旅行ポスターを生成し、各 1:2 の縦横比で貼付。自販機の商品を円柱で並べる方式を廃止。アトラスと生成プロンプトは `assets_source/textures/roads/station_equipment_atlas_01.*`。道路の既存スライスを変更せず、DX12 配列のスライス 23 に追加した。

最終 `web-ui-release` 全ビルド成功（`out/dev-check/build-20261005T151553Z-50ba5fa9.log`）。駅の素材・形状・通行余地・表示方向・LOD の関連 14 テストが成功（`out/station-polish-20261005/verified-tests.log`）。全 CTest の再実行はしていない。

検証用都市は前回の隔離プロファイルの Station 5 を読み取り、別の出力プロファイルで撮影した。保存元の SHA256 は撮影前後で一致。検証先は `out/station-polish-20261005/`。昼夜の `day-v2/`・`night/`、近接の `final-detail-*/result.txt.scene.png` と撮影スクリプトを保存。これらは美術の確認用で、今回の FPS 性能合格を意味しない。最初の撮影では actor readiness が成立しなかったため停止し、その後は readiness を要求しない静止画撮影を使用した。頂点破損の解決を示すものでもない。

エレベーターのかご・乗降処理と販売機能は追加していない。まず上下階を結ぶ経路と移動時間を持たせ、入口で人物を非表示、出口で再表示する方式を提案している段階。この最初の近景修正では売店位置を維持したが、その後、上記の追加修正で予約領域・入口通路も含めて変更した。

### Windows 駅・頂点破損の検証（2026-10-05）

**master への最終合格判定は保留。大量生成時の頂点破損は Windows で再現し、原因・修正とも未確定。** 以下はこの日のビルドと条件に限定した結果。

- `python3 -X utf8 -B scripts/dev_check.py build` による `web-ui-release` の全ビルド成功。ログ: `out/dev-check/build-20261005T130503Z-202efb0e.log`。WinSDK の `near` マクロとの衝突、変数の隠蔽、定数条件警告を修正。
- 全 CTest は初回 190/193 成功。失敗した既存の電柱追加後の描画予算、ホーム高さ変更後の屋根検査、非同期シーン完成前の新京判定を修正。その後、駅・交差点・人口フィクスチャ・頂点診断・非同期道路・新京の関連 37/37 が成功し、メインテストの `--terrain-edit-only` と `--junction-render-only` も成功。修正後の全 193 件一括再実行はしていない。Web 駅 UI テストは 39 件成功。
- 延長確定時に料金徴収が失敗・例外となる場合の駅状態の巻き戻しを追加。遠方の道路・建物編集で変わらない駅の群衆経路を再構築しないよう修正。行き止まりに接する鋭角道路の切り戻しを改善し、15/20/25/30/45 度で幅 1.2 m の歩行経路の接続を検査。交差点間の距離制約は維持。
- Windows の実画面で DX12 の駅・線路・建物・影・看板、WebView2 の日本語 UI を確認。通常の衝突で延長不可となる赤いプレビュー、Anarchy 有効時の配置、標準地上駅の新設、3 両 65 m → 8 両 165 m の延長と費用減算、Undo による駅と資金の復元、売店・エレベーター一式それぞれの設置・撤去・Undo を操作確認。これは全駅形式や全材質の美術合格を意味しない。
- 保存後に別プロファイルで読み直し、Station 5 の 3 両 65 m、売店 #1、エレベーター一式 #2、資金が保持されることを実画面で確認。保存元は `module-ui/profile/Metroplex/saves/cities/fixture-50000-4d4554524f504c58/city.mplxsave`、読込先は `module-reload/profile/`（下記検証ディレクトリ内）。
- 既存セーブ 204 ファイルを検証前に退避し、検証には別プロファイルを使用。検証後の SHA256 比較で変更・欠落は 0。バックアップと SHA256 一覧は `out/windows-station-verification/20261005-213819/original-saves*`。
- RTX 3080、High、1920×1080、50K 都市の中央駅を固定視点で 30 秒測定: 平均 **70.2 FPS**、1% low **45.2 FPS**、GPU 約 **14.0 ms**。ゲームと WebView2 の合計 RSS 最大 **2.04 GiB**、private **2.63 GiB**、専用 GPU メモリ **1.22 GiB**（メモリは 2 回のサンプル）。新宿級の混雑、200K、長時間プレイの合格根拠にはしない。

検証ログは `out/windows-station-verification/20261005-213819/` の `ctest.log`、`recheck.log`、`terrain-main.log`、`junction-main.log`。性能の条件・バイナリ同一性・数値・PNG は同ディレクトリの `perf-station/`。再測定用 `scripts/run_ui_soak.ps1` は `-CameraX/-CameraZ/-CameraYaw` で位置・向きを指定でき、`-SceneCapture` は PNG を出力する。

頂点破損は 8 worker と 1 worker を含め 4 回再現した。1 worker のログでは、コピー元の `flags=0x9501` に対してコピー先は `0x1501` で、頂点内 byte 41 の 1 bit が異なる。4 回の破損頂点アドレスのページ内オフセットは `0x260`。固定パターン検査と、約 3,258 万頂点の生成・結合・再確保・元バッファ保持を含む分離検査 4 回は成功したが、実処理のストレス検査は引き続き失敗する。ハードウェア、コンパイラ、別処理の書き込みのどれが原因かは断定できない。オプトインの全バイト比較、読み直し、独立した再コピー診断を追加したが、破損データを補修して隠す処理は入れていない。手動診断は `docs/02_TECHNICAL.md`、証拠は `out/vertex-stress-windows-one-worker.log` と `out/vertex-stress-windows-reread-probe.log` などを参照。

残件: 頂点破損の原因特定と修正、全駅形式の乗客動線と大規模混雑、近距離人物生成の高速化、エレベーターの昇降・乗客輸送、販売・決済、アセット作者向けの任意枠編集と保存仕様、希望画像に合わせた人物・看板等の美術と実景鏡、10–13 度の鋭角や極短多差路。発車標の ETA は実時刻の時刻表システムではない。今回の設備用新設駅は接続した旅客輸送の通し試験には使用していない。

詳細な過去作業報告と `out/` の検証成果物は整理済み。この一覧は未確認の外部ゲートと、コードだけでは完了を証明できない項目に絞る。

- Steamworks に実績スキーマを公開し、実アカウントで解除を確認する。公開状態はコード外。
- `05_STEAMWORKS.md` の 2026-11-20 向け要件（登録 Interface 言語、Express / Limited Express、Steam 起動設定）と実装差分を解消する。外部ストアの現況はこの監査で確認していない。
- SUPPORT の窓口は現在 private リポジトリの Issues。一般購入者がアクセスできる正式窓口を決定・検証し、配布文書を更新する。
- この変更の Linux 検査は Windows `web-ui-release` と DX12/WebView2 の受入試験の代替ではない。
- 水・空・浜・夜窓・色調・電線の変更は、全画質の昼夜と地上/俯瞰で Windows 実機を確認する。HLSL のコンパイルと定数バッファ検査だけでは描画品質や GPU 時間を証明しない。
- 列車のクリック・輪郭・ETA・単編成削除・前面展望と、資金から公共サービス予算への導線を本番 WebView2 で確認する。地形編集、橋の下、ロード後、削除連打、150% 表示倍率も対象とする。
- 最低 PC での長時間確認、150% 表示倍率、初見プレイを実施する。
- 近景美術と大都市の性能を、現行ビルド・現行条件で再確認する。古い測定値は現行の合格根拠として使わない。
- 複数都市圏、港スタート、バス・路面電車を製品機能として約束する場合は、対応するゲーム経路を実装するか、ストア説明から外す。
- 専用 BGM が必要なら Music 用クリップを用意する。
- 郵便局、石炭発電所などを製品施設として約束する場合は施設種別と配置経路を追加する。原子力の配置・事故経路は追加済みだが、Windows 実機の表示・セーブ継続・復旧操作確認は必要。

`scripts/package_release.ps1` がコピーする SUPPORT / KNOWN_ISSUES は本パスで `docs/` に復元済み。

## 落としたもの（コード上すでに存在する）

### 既存基盤

- 音声パイプライン・カテゴリ音量・ミュート保存（`settings.ini`、`AudioCategory`）
- ツールバーの意味アイコン（`icon_manifest.inc`、`data-ui-icon`）
- ゾーン密度天井（`zoning_density` → `ParcelRecord::maximum_density`、Inspect に表示）
- 敷地問題マーカー（`engine/ui/building_problems.h`、画面最大 32、Web `buildingProblems`）
- 情報オーバーレイ（`OverlayKind`）
- High プリセットの TAA（`Dx12Renderer`、quality 2）
- 鉄道縦断サンプリング（`engine/rail/rail_vertical_alignment.h`）
- New Game の地形プリセット（`TerrainBlueprintPreset`）
- Steam 実績クライアント（カタログ 10、セーブビット、資格フィルタ）
- 成長カタログ選択 `GrowableBuildingCatalog::select`（用途×密度×レベル）

## フィクスチャとストア画

`--play-city=` はショーケース。New Game の資金・チュートリアルとは別。キャプチャ専用の露出は通常プレイのグレーディングを変えない。旧 suite_v24x ハッシュはスナップショット。
