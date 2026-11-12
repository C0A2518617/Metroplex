# 現在地（2026-11-12）: キーアート V1、夜の看板、街の見た目

ブランチ `feat/keyart-v1`（master へ統合済み）。次の PC（RTX 3080）に移る前の区切り。**ここから再開するときは、この文書と `key-art-target-2026-11-12.md` を読む。**

## 1. 目標（ユーザー決定）
- **売り物の1枚（キーアート）**: 私鉄の地上駅前＋商店街＋詰まった住宅地、夕方、ミニチュア風、高さ 100〜200m の斜め俯瞰。目標の絵 `docs/records/key-art/keyart_target_b.png`（B案）。
- 詳細・反省は `key-art-target-2026-11-12.md`。見た目は**建物単体でなく、この構図で判断する**。

## 2. できたこと（コミット済み）
| 領域 | 内容 | 主な場所 |
|---|---|---|
| 固定の世界 `keyart` | 1km 四方の町（駅・ロータリー・商店街・生活道路・私道・畑・校庭・公園・神社・駐車場・線路沿いの柵と架線柱）。撮影 1 枚が約 5 分 | `engine/app/keyart_world.h`、`main_parts/keyart_world_setup.inc` |
| 土地 | 帯状の地割り（隣と境界を共有）、矩形の敷地の地面、旗竿地、位置指定道路（幅 4m の行き止まり 239 本）、畑（畝・ハウス・果樹）、月極駐車場、塀・生け垣。建物 5,593 棟、屋根面積は住宅敷地の約 74% | 同上 |
| 建物の仕様 | `*-ka-*` 16 個（勾配屋根の住宅、アパート、マンション、店舗、雑居ビル、神社の仮置き） | `assets_source/buildings/specs/` |
| 神社 | 専用メッシュ（鳥居・参道・灯籠・狛犬・手水舎・拝殿・本殿）＋テクスチャ 8 枚（ID 1453〜1460） | `engine/graphics/reference_batch/shrine.h` |
| 光と色 | 夕方の直射光を復活（日没を 18:45 に延長）、暖色の補助光・逆光リム、夕方のグレーディング、窓・店・街灯の発光、壁と屋根の色のばらつき、霞 | `day_night.h`、`look_grade.h`、shaders |
| 夜の看板 | 28 の架空ブランド（組版）の横・縦看板、垂れ幕 16 種、屋上ロゴ、駅名板、アニメのビジョン 14 枚（AI 画像）。ベランダ面・側面の隙間の判定 | `scripts/signs/`、`engine/assets/procgen/night_signage.*` |
| 道路の所有 | `CorridorOwnership`（Public 既定 / Private）。セーブ v32（v31 は Public で読める）。**振る舞いは未実装** | `engine/corridor`、`engine/persistence` |
| フォント | OFL 59 書体の取得スクリプトと一覧（ttf は git に入れない） | `scripts/signs/fetch_fonts.py` |
| 道具 | 暖色・彩度の指標 `scripts/look_metric.py`、建物単体の夜の撮影ループ `scripts/night_loop.sh`、撮影設定 `scripts/mv/ka_cmp_dusk.json`・`ka_cmp_day.json`（look ブロック付き） | |

## 3. 現状の数値（夕方 18:33、同じ画角）
`python3 -W ignore scripts/look_metric.py docs/records/key-art/keyart_target_b.png <画像>`

| 指標 | 目標 | 現状 |
|---|---|---|
| 暖色で鮮やかな画素 | 24.7% | 30.1% |
| 平均彩度 | .34 | .33 |
| 赤÷青 | 1.48 | 1.45 |
| 明るい画素 | 4.1% | 17.6%（空と霞が明るい） |

## 4. 分かった重要なこと（再発防止）
1. **目標の絵の読み違い**: 「低コントラスト・控えめな色」は誤り。目標は金〜橙に輝く鮮やかな暖色。指示書にこの誤りを書いたため、色づくりが全部控えめに引っ張られた。
2. **街が青灰色だった根本原因**: 18:10 に太陽が地平線の下になり、直射光がゼロだった（`day_night.h`）。色補正をいくら触っても直らない。
3. **にじみ（bloom）で窓をふわっとさせる試みは効かなかった**: 窓の HDR 値が閾値に届かず、窓は数画素でエネルギーが薄まる。閾値・係数を大きく変えても画像がほぼ変わらない。元に戻してある。
4. **窓の光が周りを染める「街の灯りマップ」は未実装**: 共通ルートシグネチャが 64 DWORD の上限に達しており、テクスチャを渡す場所がない。描画の構造変更が必要（大きい）。街灯の光だまりも、遠景では路面にしか当たらない。
5. **MV 撮影は「写真モード」で動き、レンズぼけが手前までかかっていた**。keyart の世界では `photo_blur=0`・`playDof=0` にし、ティルトシフトだけ使う。
6. **起動時の検証で落ちる条件**: 建物の縮尺は 0.5〜2.0（下限 0.35 は不可）。結び付ける道路は、各向きに「車が通れる車線」が必要（自転車レーンや一方通行 1 車線だけは不可）。
7. **カメラの `pitch` は真下からの角度**（大きいほど水平に近い）。空と山を入れるには 1.2〜1.25。
8. **Codex の使い方**: `( ... ) &` で切り離すと完了通知が来ない。直接 `run_in_background` で実行する。並列起動のときは、指示書のファイルを書き終えてから起動する（競合で失敗した）。
9. **実在ロゴは使わない**。実在の看板・航空写真は「作りの原則」の参考にだけ見る。

## 5. 残っている差（目標との比較）
1. **建物の見た目の幅**: 家が小さく同じ大きさの箱に見える。屋根の形・大きさ・向きのばらつきが足りない。
2. **駅前の特別感**: 駅舎が小さく、商店街が住宅と同じ密度に見える。
3. **昼の色**: 屋根が暗い灰青一色。
4. **ミニチュア感**: ぼかしは遠景の上だけ。目標は上下の端がぼける。
5. **窓の光のにじみと、周囲を染める光**: 未実装（上の 3・4）。
6. **撮影が 317 秒**（目標 5 分）。
7. **看板**: 街の中の見え方（側面の隙間判定、垂れ幕の密度）は、撮影が遅く未確認。窓の室内画像（window_room 10 枚）は窓に未接続。
8. **山**: 夕方・昼とも見えるが、岩肌・密度は目標より粗い。

## 6. 次にやること（提案）
1. 建物の幅（屋根の形・大きさ・色のばらつき、仕様の追加）。
2. 駅前（駅舎・ロータリー・商店街を大きく、店の灯りを集める）。
3. 光: 街の灯りマップ（ルートシグネチャの構造変更。Sol 向き）。
4. ミニチュアのぼかし（上下の端）の再検討。
5. 私道の所有の振る舞い（維持費の付け替え、UI）はアップデート向き。

## 7. 既知の問題（今回の変更と無関係と報告されたもの。未確認）
- テスト失敗: `asset_station_train`、`asset_preview_tests`（既存シェーダー文字列の期待値）、`build_script_tests`（性能スクリプト欠落）、資産公開（`unsafe or immutable published path`）。
- ハチヨウの `--ui-screenshot` は WebView2 が失敗して使えない（MV の `render_cut.ps1` 経由は動く）。
- ハチヨウ全体の撮影は 1 枚 20 分以上（原因は未計測。keyart の世界は 5 分）。

## 8. 再開の手順
```powershell
./build.bat build
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/mv/render_cut.ps1 -Cut ka_cmp_dusk -Json scripts/mv/ka_cmp_dusk.json -Overwrite
python3 -W ignore scripts/look_metric.py docs/records/key-art/keyart_target_b.png out/mv/ka_cmp_dusk/main/frame_000000.png
```
- 建物単体: `python3 scripts/spec_shot.py --hour 22 --view game40-front,game40-corner assets_source/buildings/specs/<spec>.json`
- 看板のアトラス: `python3 scripts/signs/pack_atlas.py`（画像）、`scripts/signs/brand_signs_all.py`・`brand_banners.py`（組版）。フォントは `python3 scripts/signs/fetch_fonts.py` で再取得。
- 3080 機では、GPU が速くなるので、撮影・起動の時間を測り直す（このノート PC の値は上の通り）。
