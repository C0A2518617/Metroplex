# 店舗歩行者の小規模試作

初期対象は **ID8 八百屋 revision6** と **ID9 喫茶こもれび revision2**。追加9店舗の対応は末尾「Daily-shop successors」に記載する。初期実装では店舗モデル・保存形式・経済需要を変えず、カメラ付近に装飾用の来客を表示する。実装は [storefront_pedestrians.h](../engine/graphics/storefront_pedestrians.h)、[cpp](../engine/graphics/storefront_pedestrians.cpp)。2026-10-12、開始点 `1770b2866068b4300c80a20a8ee73cc24babbf41`。

## 動作と上限

- 八百屋：実在する歩道 → 店頭商品を見る（4秒）→ 奥の商品を見る（3秒）→ 支払い（3秒）→ 通過済み経路を逆順に戻って退店。
- 喫茶店：実在する歩道 → 入口 → 注文（3秒）→ 椅子横で滞在（8秒）→ 通過済み経路を逆順に戻って退店。**着席アニメーションは未実装**。椅子の座面を立位の人で貫通させず、椅子横の空いた位置を使用する。
- 店舗中心がカメラ注視点から100m以内、カメラ `world_height < 200`。近い店舗を距離・ID順に最大12棟、各1人まで。狭い店内の対向・追越し・複数人の列は実装しない。歩道上の他店舗の客との群集回避は未実装。
- 固定20Hz、1m/s。開始待ち時間と外見は建物IDから決まり、乱数や市民全員の経路探索はない。退店後6秒待って次の客を出す。客数、売上、雇用、需要には一切加算しない。
- `shaders/retail_operations.h` の既存営業時間をそのまま使う。Closingになると新規客を止め、滞在を切り上げて退店する。Closedへ飛ばした場合は即座に表示を消し、閉じたシャッターや扉を通り抜けない。写真時計の変更は一時停止中も反映する。
- 未接続、道路撤去、障害物増加、対応外revision・縮尺・建設状態、遠距離では表示しない。世界の置換／ロード時にリセットする。歩行者の状態は保存しない。

## 資産ローカルの契約

座標はメートル、Y上、+Zが店の正面。床上の足元座標を記述する。身体の見かけを店舗に合わせて縮めない。

|資産|歩道接続点 X,Y,Z|入口／活動点|予約幅|
|---|---|---|---|
|八百屋 rev6|−0.04, 0.12, 2.90|商品 −0.04,0.12,1.75／−0.04,0.12,0.50、支払い 0.05,0.12,−0.95|0.80m|
|喫茶店 rev2|1.34,0.13,4.25|入口 1.34,0.1525,3.18 → 1.34,0.162,2.75、注文 1.25,0.162,−1.60、椅子横 0.30,0.162,0.55|0.80m|

除外領域は現行 `AssetDocument` の実寸・XYZ回転・配列展開から生成する。壁、商品、棚、椅子、机、レジ、設備、看板、営業中の開いた扉と取手を含む。閉店時専用の扉／シャッターは除外領域の対象外とし、営業時間によって通行自体を止める。高さ0.20m以下を床、2.40m以上を頭上物として除外生成から外す。初期2資産と追加9店舗について実メッシュの歩行包絡・床支持検査を行っている。この閾値をさらに別の資産へ無検証で適用しない。

共有歩行者メッシュの歩行包絡（進行方向±0.525m、横±0.347m、高さ1.858m）を使い、線分全体を拡張した障害物との交差を調べる。点だけの判定にはしない。反転時は180度の補間による腕の大振りを行わない。縁石／敷居の段差付近では既存描画器の足・脛補正を用いる。

設置時は描画と同じ `fitted_building_occupancy_footprint`、offsetの敷地内制限、`sample_building_grounding` を用い、ローカル経路へ建物の回転・位置・設置高を適用する。縮尺1以外や不適切な基礎は未対応として表示を止める。別棟、公共／設備施設、駅・車庫の予約領域、地上線路を避ける。

## 既存基盤とキャッシュ

`discover_public_sidewalk_connection` は既存の駅用歩道探索の物理判定を共有する。駅の改札・ホーム情報を店舗の架空データで代用しない。実際の道路帯、道路家具、交差点、横断箇所、勾配、水面、車両出入口の条件を引き継ぐ。歩道端と店舗の隙間は最大0.12mだけ許可する。橋渡しの床や新しい道路を生成せず、利用できない接続は無効にする。

店内は短い事前定義列で、新しいnavmeshはない。接続経路は道路・地形・建物・道路断面定義／車両出入口・外部障害物・鉄道形状の変更時に再生成する。通常はrevisionの照合と12棟以下の距離確認だけ。カメラが16m移動した場合に対象を選び直す。変更検査は都市の建物数に比例する走査を含む。外部から可変参照が渡された建物システムでは安全のため走査へ戻るが、同じ幾何スナップショットなら客と経路を保持する。**都市全体の同期コストを一定時間とする実装ではない**。

見える人は `append_station_pedestrian_visuals` の既存市民メッシュ・外見・歩行テンプレートを使う。`main.cpp` の既存固定tick、動的列車／駅歩行者オーバーレイへ接続している。Farでは人のメッシュを出さない。既存の駅客人数と店舗客人数は別管理。

## 他資産に追加するとき

1. 正確なUUID/revisionと寸法を指定し、入口から活動点までを実メッシュに沿って書く。旧revisionには勝手に適用しない。
2. 活動点を増やす前に幅、床支持、頭上空間、開いた扉、看板、自転車、設備と退店経路を確保する。
3. 除外領域の保守的な箱で通ることを確認し、NearとCompactの実三角形でも連続包絡を検査する。段差の足元は描画する歩行者メッシュで確認する。
4. 回転、offset、設置高、接続なし、閉店、編集／撤去、カメラ移動、人数上限を試験する。経済計算や保存データへ装飾人数を混ぜない。
5. 頂点・三角形、同期CPU、tick CPU、描画メッシュ生成CPU、GPUを別々に計測する。画像のレンダラーと省略した要素を明示する。

## 再現・受け入れ

```sh
cmake --preset web-ui-release
cmake --build --preset web-ui-release
# Linux: Windows本体とmetroplex_web_ui_probeは提供されないため適用可能なターゲットを使う
cmake --build build/web-ui-release --target metroplex_storefront_pedestrian_tests -j 4
build/web-ui-release/bin/metroplex_storefront_pedestrian_tests assets_source /tmp/storefront-review
python3 docs/visual-reviews/storefront-pedestrians-2026-10-12/render.py /tmp/storefront-review docs/visual-reviews/storefront-pedestrians-2026-10-12
```

[検証記録・経路画像](visual-reviews/storefront-pedestrians-2026-10-12/README.md)。Linuxの画像は実メッシュと実行時poseのCPU診断であり、ライブゲーム／DX12のスクリーンショットではない。Windowsでのビルド・動作・影／GPU時間は未検証。全11種類の限定来客対応を実装済み。専用管理UIは未実装。

## Daily-shop successors (completed 2026-10-12)

The bounded trial additionally recognizes ID10/56/59/66/67/82 revision2 and ID91/92/93 revision1. ID10 uses schedule3 (finite times always open); ID59/93 use schedule2 (08–22:30, closing until23); the other six use schedule0 (08–20 trading, closing until20:30). `daily_shops::layout` supplies each local door position, facade depth and reserved lot size. The continuous1.2m door/right aisle leads to browse/pay stops (59/93 order then dwell beside a booth); the three-shop row routes visits only to the central diner. Placement rotation, the conservative object/mesh obstacle sweep, disconnected suppression and existing global12-person cap remain in force. No city-wide indoor pathfinding or economic rules are added.

The old six replaced rev1 documents remain in the catalogue archive and do not acquire these routes. Existing ID8/9 routes are unchanged. Current and old-revision save roundtrips, four rotations, Near/Compact gait clearance, closing exit, midnight24h operation and distance suppression are covered by the daily-shop and storefront tests. See [delivery images, LOD counts and verification limits](visual-reviews/daily-shops-2026-10-12/README.md). ID82 retains every original exterior object/material except closed-state tags and uses a0.12m floor; other added routes use0.15m. New interiors are explicitly assumed designs. ID82 appears only once in completed-site indices. See the route cutaway images and all eleven type mapping in the delivery record.

## Medium-commercial first batch (2026-10-12)

ID49/50 revision2 add bounded ground-store visits via `medium_commercial::layout`. Their upper residential/clinical appearance adds no simulated population, medical service or indoor exploration. Existing12-person cap and closing exit remain. These two entrants request0.525m road-furniture clearance during sidewalk candidate selection; the previous station/low-shop default remains0.36m. Actual Near/Compact gait sweeps across four rotations, forbidden parcels and missing roads are covered. See [first-batch record](visual-reviews/medium-commercial-2026-10-12/README.md).

中密度第2便（11/39/73 rev2、塾・昭和テナント・飲食雑居）の制作/照明領域15/営業時間/回帰基準は [制作記録](visual-reviews/medium-commercial-batch2-2026-10-12/README.md) を参照。49/50および低密度の公開revisionを変更しない。

中密度第3便（53スーパー・58百貨店・12駅前商業 rev2）と11/39/73のCompact改善は [制作記録](visual-reviews/medium-commercial-batch3-2026-10-12/README.md)。前便Near/Farはhash不変。照明領域14、道路設備による接続拒否、実距離/投影画素のLOD比較を追加。残りは68/41/75。

中密度最終便（68家電/家具・41ビジネスホテル・75娯楽 rev2）で全11棟完成。全ID/revision・LOD量・同条件昼夜一覧・商業シミュレーションとの境界・営業時間・検証限界は [最終納品記録](visual-reviews/medium-commercial-batch4-2026-10-12/README.md)。41ロビーは24時間、客室風窓は独立点灯。照明領域13を共有し、既存の最大12人の地上限定経路だけを再利用する。先行8棟の全LOD/配色と旧170Nearはhash一致。


## 高密度商業 第1便

ID14/32/60のrevision2は入口x=-5m、床0.15mの地上経路を使う。従来の最大12人・近距離100m・20Hzを維持し、デッキや上階へ探索を追加しない。ID32は地上共用商業の延長営業、それ以外は日中小売。4回転、道路設備、閉店、未接続fallbackの検査と参考画像は [制作記録](visual-reviews/high-commercial-batch1-2026-10-13/README.md) を参照。旧revisionは新経路を有効化しない。


第2便13/46/76も地上x=-5の限定経路を使用する。13のロビー常時照明と、08–22:30の商業来客経路を区別する。46は日中小売、76は日中売場と延長営業の映画館入口を分け、上階探索を追加しない。全4回転/閉店/道路遮蔽/未接続は[第2便検査記録](visual-reviews/high-commercial-batch2-2026-10-13/README.md)を参照。

高密度商業第3便（69/74 rev2、8/10棟）の実寸・時間帯・限定経路・LOD・検査は[制作記録](visual-reviews/high-commercial-batch3-2026-10-13/README.md)と[続行手順](visual-reviews/high-commercial-batch3-2026-10-13/RESUME.md)を参照。


高密度商業最終便で全10棟完成。33/45 rev2と32 rev3を追加し、公開旧198revisionを保護。45の狭小専用入口と照明領域15、32 rev2の経路・保存互換、全10棟LOD/昼夜一覧/検査限界は[最終納品記録](visual-reviews/high-commercial-batch4-2026-10-13/README.md)を参照。CPU参考描画とWindows/DX12未確認を区別する。
