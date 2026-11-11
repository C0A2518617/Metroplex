# 取水・井戸・放流・中継と河川水質（2026-11-11）

対象: `feat/water-sim`。ゲーム起動・撮影は行わない。3D施設メッシュと撮影モードは W-VIS 担当で、本変更では編集しない。

## 配置と施設

指定された enum の並びを `RecyclingCenter` の直後に `WaterIntakePump, WellPump, SewageOutfall, SewageLiftStation` として追加。既存 enum にはその後にも公園・発電・通信施設があるため、それらより前に挿入した。保存側も同じ順序。意味の異なる旧番号を誤読しないよう保存形式31、最低読込形式31とした。

|施設|敷地m|建設費|維持費/月|容量・効果|
|---|---:|---:|---:|---|
|取水ポンプ場|30×25|2500|2|100〜2500、流量依存|
|井戸ポンプ場|12×12|1250|1|最大500、地域の井戸で分配|
|放流ポンプ場|30×25|2500|1|放流2500|
|中継ポンプ場|14×12|1250|0.5|近傍の下水管建設費25%減|

金額は既存の内部通貨単位。難易度の建設費・維持費倍率と既存UI通貨換算を適用する。

- 岸までの距離は**敷地の水側前端**から0〜10mと決定した。中心距離では奥行25mの乾いた敷地を置けないため。64方向・最大60mを探索、岸位置を二分探索で補正し、+Zを水へ向ける。敷地全体を1m間隔で検査し、水上配置を禁止する。プレビューと確定時で同じ判定を使い、確定時にも再検証する。
- 井戸・中継は敷地の外接円から岸まで30m以上。井戸の簡易地下水条件は水位以上、水位+80m未満。地下地質は未モデル化。
- 新4施設では道路への角度・位置吸着と道路接続必須を外す。管で接続する。道路・鉄道・他施設との衝突、整地条件、資金判定は既存処理を使う。Anarchyでも水際・水上・地下水条件は免除しない。
- W-VISの寸法実装が未統合でも配置寸法が変わらないよう、参照側に指定値を持たせた。
- 中継効果は管線の**中点から100m以内**、25%減、重複しても加算しない。既存下水網は標高・勾配を持たないので、昇圧の代替として選択した。プレビュー費用と実支払は共通関数。

## 給水・処理・健康

- 新しく建てた浄水場は処理施設のみ。既設の開始都市・外部契約の Reservoir は維持する。取水ポンプは RiverIntake の Source ノード、井戸は Groundwater の Source ノード。
- 河川取水量は `20 × accumulation`、最低100。Stream上限500、River上限1500、MajorRiver上限2500。湖・海は2500。分類閾値は HydrologyConfig を使う。
- 井戸は128m角の帯水域ごとの500を公共井戸で等分。既存の民間井戸処理は公共取水後の未利用量のみ利用するため、同じ取り分を競合する。有限の再生可能流量枠による簡易モデルであり、地下水位の時間積分は行わない。
- 原水品質は `q = 1 / (1 + concentration)`、濃度10以上で取水停止。濃度が戻れば自動復旧。地形変更で配置条件を失った取水も停止する。
- RiverIntakeから管で到達可能な浄水場へ原水を割り当て、処理後はその浄水場のノードから配水する。未処理水を消費者へ直接流さない。原水輸送分は配水側の管容量から差し引く。
- 原水汚染負担 `b = Σ(capacity × (1-q)) / 全有効水源容量`。処理容量を `capacity/(1+2b)`、浄水場の維持費を `1+3b` 倍。処理後品質は `min(1,q+0.65)`。処理負担は網全体の簡易指標であり、薬品収支や施設別の処理工程はない。
- 配水量で加重した品質が既存の `drinking_water_quality`、健康ストレス `+0.6 × (1-quality)`、助言へ伝わる。新しい健康指標は増やさない。

## 下水と汚染輸送

- 下水処理後の流量を実際の管で Outfall ノードへ配分する。管の向き・有効状態・残容量を尊重し、処理場へ入る下水で使った容量も消費する。
- 放流口に送れない処理水は処理場付近から排出する。未接続・容量不足の処理場で従来のサービスを失わない。処理水の残留負荷は流量の10%（処理効率90%）。
- 未処理・超過分は既存 Runtime の `sewage_unhandled` を発生地区で負荷に変換する。同じ未処理量を放流口でも加算しない。
- 既存 `Source.water × 100` を負荷とする。工業の排水負荷は工業強度の0.1、都市地表流出は稼働建物床面積/500000を Source.water として追加。
- `WaterQuality` は固定順のトポロジカル走査。各セルで `濃度=負荷/(10×max(1,accumulation)×希釈率)`、下流へ `exp(-距離/2000m)/希釈率` を掛けて移流。合流では負荷を加算する。希釈率は河川1、湖5、海20。
- `RiverQuality` は地形更新時に乾いた排水セルを最初の河川・水域セルへ圧縮し、そこまでの減衰を事前計算。watershed_idをまたぐ接続は作らない。閉じた流域の負荷は他流域に漏らさない。湖・海の完全混合・潮流は扱わず、流入セルで希釈する。
- 最大寄与の上流負荷のIDを濃度と一緒に伝播。通知とadvisor evidenceに取水施設ID・座標・濃度、主な上流汚染源ID・座標を表示する。施設以外の源のIDは各更新の固定走査順による診断用ID。
- 濃度は保存せず再計算。水源の種類・品質・容量・停止状態、Outfallノード、配置kind・向きは既存ネットワーク保存経路に含める。新規配置・復元後は更新を無効化して次の更新で再計算。

## 更新頻度と計算量

水質を含む環境更新は50 simulation tickごと。水質輸送は河川・水域セル数Rと負荷源Sに対し **O(R+S)**、保持量 **O(R+H)**（Hは元の水文セル、座標索引を含む）。水文・水域ハッシュが変わった場合だけO(H)で経路を再構築する。施設の岸判定は1施設あたり上限64×60点と敷地サンプル。配管の2段階割当は既存ネットワーク探索を使うので、水質輸送の線形評価とは別。

描画は水質ビューを開いているときだけ。5tickごとに矢羽の位相を更新する。RiverSegmentのfrom→to方向、24m間隔、0.3m/tick。可視範囲外は省略し、河川メッシュは50万頂点で打ち切る。水域のsurface_levelより上へ描く。色は濃度0で緑、1で茶、2以上で赤。青いINと橙のOUTを施設位置に表示する。

実都市での実測時間はゲーム起動禁止のため未計測。水文スナップショットの範囲外には経路を推測して追加しない。

## 変更箇所

- `engine/water/water_quality.h`: 数値輸送、乾いた経路の圧縮、取水容量。
- `engine/water/water_facility.h`: 施設分類、岸・地下水・敷地判定、中継割引。
- `engine/water/water_utility.{h,cpp}`: Source/Outfall型設定、原水→処理→配水、品質と処理費、処理水の放流経路。
- `engine/environment/environment_runtime.{h,cpp}`: 水質負荷源の公開、都市・工業流出。
- `engine/graphics/water_quality_overlay.h`: 濃度色、下流矢羽、取水・放流ラベル。W-VISの施設描画ファイルは変更しない。
- `engine/app/main_parts/water_quality_update.inc`, `world_state_setup.inc`, `frame_simulation_step.inc`: 負荷収集、源の更新、通知、更新周期。
- `player_commands.inc`, `frame_simulation.inc`, `frame_presentation.inc`, `utility_coverage.inc`: 配置・確定、管網接続、建設費。
- `city_restore.inc`, `utility_coverage.inc`: 復元時再計算、保存kind変換。撮影セットアップは変更しない。
- `frame_preview_upload.inc`, `frame_prefix.inc`, `render_data_builders.inc`, `frame_web_ui_snapshot.inc`: 表示更新、施設名、カタログ、点検情報。
- `helpers.inc`, `ui_controls.inc`, `web_ui_messages.inc`, `engine/app/web_ui_mapping.cpp`, `build_script.h`, `main.cpp`, `city_systems_wiring.inc`: 施設諸元、操作経路、課金。
- `engine/ui/player_ui.{h,cpp}`, `web_message_contract.cpp`, `rml_construction.cpp`, `advisor_news.{h,cpp}`, `frame_advisor_news.inc`: enum・コマンド契約・RML・助言。
- `engine/persistence/world_save.{h,cpp}`: 保存kind、Operating record検証、形式31。
- `workplace/ui/src/features/build/BuildTray.tsx`, `components/PlacementHint.tsx`, `hud/InfoViewPanel.tsx`: 日英メニュー、配置理由、水質凡例。
- `tests/water_quality_tests.cpp`, `water_facility_save_tests.cpp`, `cmake/MetroplexTests.cmake`: 決定論・配置・経路・保存テスト。既存environmentの直接飲用水テストはGroundwaterへ変更し、UI契約の期待kindを更新。見た目を固定するテストは追加しない。

## 検証と実機確認

2026-11-12確認。ゲーム起動・撮影・コミットは行っていない。

- `build.bat build`: 製品のコンパイル・リンク・Web UI検証が成功。`out/water-sim-build.log`。
- UIの `npm run check`: 54ファイル、309テスト成功。製品ビルド内の再検証も成功。`out/water-sim-ui-check.log`。
- 新規の `water_quality` / `water_facility_save` を含む関連15テスト成功。移流・合流・指数減衰・湖希釈の既知値、反復決定論、逆順ノード、水際配置、処理を通る給水、汚染時の処理量・品質・費用、放流口から下流取水点への影響、4施設の保存復元を検証。さらに `water_streaming` / `utility_coverage_cache` の2テスト成功。`out/water-sim-focused.log`。
- 広範囲の `test-related "water|utility|persistence|save|ui|web_message_contract|environment"`: 47件中44成功、資産公開系3件が失敗。`metroplex_building_detail_tests`、`metroplex_asset_station_train_tests`、`metroplex_asset_command_tests` の公開カタログ登録処理で失敗し、最初のテストでは `unsafe or immutable published path`。代表として `asset_command` は変更前の既存チェックアウトの実行ファイルでも同じ失敗を再現した。水質機能外の資産公開処理は変更していない。`out/water-sim-related.log`、`out/water-baseline-asset.log`。
- `git diff --check` 成功。W-VISの `utility_facility_render.cpp`、`reference_batch/`、撮影セットアップには内容差分なし。

依存パッケージとBC7変換ツールは同マシンの既存チェックアウトからローカルコピーして構築した。選択したテストコマンドにゲーム実行が含まれないことを確認した。実機画面の品質は未確認であり、以下をClaudeへ引き継ぐ。

Claudeの実機確認対象:

1. 河川・湖・海の岸で乾いた敷地と+Zの向き、水上・岸からの距離の拒否表示。
2. 井戸を増やしたときの取水枠と民間井戸への残量、管未接続の取水が給水しないこと。
3. 上流の放流口と下流の取水ポンプで濃度・原水品質・処理費・健康・停止と回復が連動すること。
4. 情報ビューの白矢羽とIN/OUTラベルの視認性。W-VISメッシュ統合後の敷地・前面の一致。
5. 中継近傍で管のプレビュー価格と支払額が一致すること。新4施設の保存復元。

水面そのものの流向アニメーションは未対応。既存水面シェーダーへ河川流向を渡す経路がないため、今回の矢羽は情報ビュー上のメッシュとして実装した。
