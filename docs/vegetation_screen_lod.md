# 画面上の大きさに基づく植生LOD

DX12のresident地形植生は、同じ木のNear/Mid/Farレコードの所有権と、描画する形状の細かさを別々に決める。小さな木でもNearしか読み込み済みでない場合に、詳細な頂点をすべて提出してからVSで捨てる負荷を避ける。

対象は`PreparedVegetationScene`から供給する樹木と湖岸低木。近景草、街路・建物に組み込まれた植生、旧`set_terrain_vegetation_tiles`互換経路の表示方針は対象外。世界の樹木数・配置・成長・保存形式は変更しない。

## 選択と描画

1. CPUはchunkの中心位置範囲から最近・最遠距離を取り、含まれるreadiness maskすべてについて、その供給LODが所有権を持ち得るか確認する。該当しないchunkは描画を提出しない。650/950 m、2200/3000 mの既存遷移帯、欠けたLODへのfallback、standへの移行、外周距離を維持する。境界chunkの正確な個体選択は共通VSにも残す。
2. 視錐台内のchunkについて、最大instance scaleと保守的な樹高10.5 mから画面上の高さを見積もる。透視投影は目からchunk AABBまでの最近view depth、描画解像度の高さ、垂直FOVを使う。正射影はworld heightを使う。上空のカメラでも水平距離だけで高詳細に固定しない。近クリップ面を跨ぐ範囲は高詳細側になる。
3. 推定pixel数に`DetailRadius × VegetationDetail × (0.25 / DetailPixelThreshold)`を掛け、下表を適用する。数値はこの品質補正後のpixel数であり、木ごとの厳密な画面boundsではない。

| 推定高さ | 形状 |
| --- | --- |
| 12 px以上 | 既存の所有LODの元形状を維持 |
| 8 pxより大きく12 px未満 | 既存の元形状から輪郭プレーンへの移行帯 |
| 8 px以下 | 輪郭プレーンのみ |

輪郭は9頂点・8三角形の不透明な単色面。葉カードの面積で重み付けした平均色と樹冠の実寸を元形状から求める。カメラのright/upに向け、樹冠の水平面積も投影に含めるため、真上に近い視点でも縦板が消えない。湖岸低木の高さ0.35倍、林内の幅1.25倍、個体のscale・yaw・根の位置を共通変換で維持する。既存の季節色、地形法線、雲、照明、影、情報ビュー処理を使う。

輪郭の中心には一頂点を加え、各頂点の深度をsource寸法から作った楕円体の前面に置く。樹冠中心の深度に平らな面を置くと、元の立体冠の手前側が見えている場所でも、地形の簡略形状に面全体が埋もれる場合があるためである。正射影は光／視線方向、透視投影の色パスは各頂点から目へのrayに沿って深度を補正し、投影輪郭と色を維持する。木全体の一律拡大や持ち上げでは補正しない。

法線は前面の楕円体の勾配から求め、樹冠の側面・下面の陰影を残す。幅・高さ補正後の寸法で計算し、yawを一度適用した世界法線を共通VSの出力に設定する。全頂点を上向きにすると遠景の樹冠全体が明るくなり、植物の色面積が保たれていても地面へ溶け込んで見えるためである。元形状が読める12 px以上では、葉カードを不透明なMid/Far樹冠へ追加で置き換えず、従来の所有LODを維持する。

移行率は`floor(clamp((12 - pixels) / 4, 0, 1) × 3) × 85`で0/85/170/255に量子化し、既存の安定したditherで形状間の被覆を移す。同じ率の連続範囲をまとめやすくするための量子化であり、履歴を持つhysteresisではない。Near/Midしか常駐していない場合も、その元形状とプレーンで同じ相補ditherを使う。ズーム往復時のちらつき・形状変化は移動撮影で別に評価する。

プレーンは樹種共通の形状を使う。instanceとprofileの並びを合わせ、同じタイルの連続範囲を樹種境界を跨いで結合する。カメラ移動で全木をCPU上で詰め直したり、instance bufferを再転送したりしない。既存の密集stand集約はそのまま使用し、開けた場所・急斜面・低木を一律の緑面で埋めない。

## 影

影の所有権は読み込み済みNear/Midのうち一つに固定する。色パスの可視範囲で、画面外から落ちる影を取り除かない。各cascadeのworld spanと実解像度で保守的なshadow texel数を求め、12 texel未満は同じ8三角形の輪郭を光のカメラへ向ける。それ以上は既存の96/24 texel基準のNear/Mid/Far形状を使う。色のLOD fadeは影に適用しない。

## メモリと転送量

従来の32 B `TerrainVegetationInstance`に加え、樹冠半径・中心高さと平均色・taperを持つ32 B `ForestBillboardProfile`を別のimmutable instance streamに置く。**追加32 Bは一意な世界の木ではなくresidentレコードごと**。同じ木のNear/Mid/Farが共存すればそれぞれに必要で、standレコード分も含む。907,000レコードならprofileの論理追加量は29,024,000 B（約27.7 MiB）。実容量にはタイル単位の4096 B丸め、buffer再利用の余裕、退役・pool保持がある。

profileはタイル転送時に作り、通常の8 MiB・32 allocation・約2 msの段階転送予算に元instanceと合わせて算入する。進行を止めないため最初の一タイルは処理する既存方針を維持する。生成中はタイル分のCPU一時配列、転送中は通常のUPLOAD stagingも必要になる。20樹種の元profileはCPUで一度計算して再利用する。

計測値の意味は次のとおり。

| 指標 | 含むもの |
| --- | --- |
| `vegetation_billboard_instances` / `vegetation_billboard_draws` | そのframeで実際に提出した色プレーンのinstance数・draw数。遷移中のinstanceも含む |
| `VegetationVisibilityMetrics::resident_instances` | active/stagingから描画候補になったresidentレコード数。世界の一意な木の数ではない |
| `VegetationVisibilityMetrics::upload_bytes` / `staging_max_bytes` | 元instanceとprofileの転送payload。容量の丸めとは別 |
| `live_default_bytes` | 転送を記録した元instance・profile・共通輪郭を含む、renderer全体のDEFAULT buffer容量 |
| `retired_default_bytes` / `pooled_default_bytes` | GPU fence待ち・再利用待ちのDEFAULT buffer容量。profileも含む |
| `pending_upload_bytes` / `in_flight_upload_bytes` / `pooled_upload_bytes` | 通常のUPLOAD staging容量。profile転送分も含む |

profile専用のresident GPU byte counterは設けていない。共通の`record_default_resident`と退役経路を通るため、全体の容量集計から除外されることはない。新規DEFAULT bufferはcopyを記録した時点でliveに入る。sourceのCPU配列と一時profile配列のRAMは、これらGPU buffer指標には含まれない。

## 検証

`metroplex_vegetation_visibility_tests`はreadinessの全組合せと距離境界で、CPUの範囲除外がVSで選ばれる個体を消さないこと、解像度・高度・FOVに投影値が応答すること、12 px以上の元形状維持と各所有LODからの単調な移行を確認する。

`metroplex_forest_lod_tests`は20樹種・3視点の元葉カードを独立にラスタ化した面積とプレーンを比較する。完全移行する8 px時の等価直径誤差を1.5 px以内に制限し、面積加重色・元の高さ範囲を検査する。前面深度が元の楕円体上にあり、投影位置を変えず、傾斜地形に中心面が隠れても可視な前面を保持することも検査する。旧Tinyとstandの既存検査も残す。

`metroplex_dx12_vegetation_residency_smoke`は、4樹種のNear/Mid/Farを読み込んだ小画面表示が実際に4 instances・1 draw・32 trianglesになること、色がframebufferに届くこと、回転時に再転送しないことを確認する。約22 pxでは元のNear形状の三角形数を維持し、約10 pxではNearとプレーンの両方を提出し、ズームインで詳細を戻すことも検査する。転送量の期待値は32 Bの元instanceと32 Bのprofileを合わせた値で検証する。

これらの試験は見た目と移動時性能の評価を代替しない。[比較手順](../scripts/vegetation_lod_compare.md)で同一カメラ・時刻・解像度・品質の画像とmotionを比較し、樹冠の平均明度、色面積、輪郭、遷移、影とGPU時間を確認する。
