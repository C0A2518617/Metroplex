# キーアート K2: 光・色・帯ぼけ（2026-11-12）

目標Bの画像を確認し、固定の1 km世界を100〜200 mから斜めに見る構図に向けて実装した。ゲーム起動・撮影・コミットは行わない。K1のapp／世界構築とK3の仕様JSONは変更しない。

## 3周目（壁と窓の色）

目標Bと `C:/Users/sanak/Desktop/Metroplex/out/keyart_compare_r2.jpg`（上が目標、下が2周目）を確認。壁の白さ、窓の光点の多さ、少数色の屋根が埋もれる差に対して以下を変更した。K1担当の `engine/app/keyart_world.h`、配置、カメラ、遠景地形は変更しない。

| 対象 | 3周目の値・実装箇所 |
|---|---|
| 壁の分布 | `shaders/building_palette.hlsli:25`。6 bit seedを `(seed*29+11)&63` で重複なく並べ替え、ベージュ28／暖灰20／薄茶12／白系4。64 seedが均等なら43.75%／31.25%／18.75%／6.25% |
| 壁のRGB乗数 | 同ファイル:26。ベージュ (.72,.65,.53)、暖灰 (.58,.57,.54)、薄茶 (.65,.50,.37)、白系 (.90,.88,.82)。明度差 .88〜1.04を乗算。元のspec色を保持しながら、明るい壁の反射率を下げる |
| 夕方露出 | `engine/graphics/look_grade.h:23`。追加露出1.45→1.10。look強度 .75、18:10で実効1.3375→1.075倍、+0.4195→+0.1043 EV（2周目から−0.3152 EV）。lift／gamma／gain／彩度／コントラストは2周目の値 |
| 窓の点灯率 | `shaders/night_window.hlsli:36`。共通部屋スケジュールの夕方 plateauを36%→28%。用途別の近景密度倍率は引き続き有効 |
| 窓の発光 | 同ファイル:38に夕方の発光倍率 .55を追加。`shaders/basic.hlsl:3721` のタグ付き窓・解析窓・窓画像・写真窓・店舗／公共ガラスと、`shaders/building.hlsl:454` の手続き生成窓へ適用。遠方の窓面積平均の発光にも同倍率を適用（basic:3750、building:482）。窓のHDR光量をぼかす前に下げる |
| bloom | `shaders/post_process.hlsl:776`。窓と同じ夕方係数を使い、downsampleと広いhaloのサンプル半径を従来の65%、合成の狭いbloomを70%、広いbloomを40%へ減衰（:784／:1544／:1565）。夕方のbloom全体が対象。帯ぼけの幅・強さ・撮影JSONは変更しない |
| 屋根 | `shaders/building_palette.hlsli:16`。分布は2周目と同じ灰黒34／スレート16／赤茶6／青緑4／錆茶4。RGB乗数を (.72,.73,.75)、(.98,1.04,1.12)、(1.95,.85,.65)、(.62,1.50,1.48)、(1.85,1.15,.65) に変更。安定した明度差を .90〜1.08→.90〜1.24へ広げ、暗い側の下限を保って明るい屋根を増やす |

窓の発光とbloomは `smoothstep(.35,.70,nightFactor) * (1-smoothstep(.90,1,nightFactor)) * smoothstep(.45,.55,正規化時刻)` で補間する。朝と完全な夜には追加減衰が消える。追加パス・テクスチャ・描画設定キーはない。

3周目の確認結果:

- `build.bat build`: 製品シェーダー・C++・実行ファイルのリンク・Web UI配置検証まで完了。ログ: `out/k2/product-r3-final.log`。初回は神社テクスチャ8枚がLFSポインタだったためBC7変換が失敗した。本体worktreeの画像をポインタのSHA-256・サイズと全件照合して復元し、再ビルドで8枚のBC7変換も成功。画像の内容差分はない。初回ログ: `out/k2/product-r3.log`。ビルド内のWeb UI検査も54ファイル・309件成功。
- `build.bat test-related "visual_inspector|color_space|procgen_building|authored_texture|growable_presentation"`: 既存CPUテスト6/6成功。ログ: `out/k2/related-r3.log`。エラーダイアログ監視を起動して実行し、検出なし。
- LFS画像を正しく比較し、LFSの一時保存先だけをこのworktree内へ指定した `git -c lfs.storage=C:/Users/sanak/Desktop/Metroplex-wt-ka-look/out/k2/lfs -c filter.lfs.process='git-lfs filter-process' -c 'filter.lfs.clean=git-lfs clean -- %f' -c filter.lfs.required=true diff --check`: 成功。新規テスト・ゲーム起動・撮影・コミットなし。

適用範囲・未確認: 白系6.25%はパレット選択の割合で、実際の棟数比は配置seedの分布に依存する。壁・屋根の補正は既存と同じ不透明・非発光・テクスチャなしのタグ付き面が対象。28%は共通部屋スケジュールの値で、専用住宅／店舗の独自営業時間・回路と遠景プロキシの点灯率は置き換えない。遠方窓の面積平均キャリアは発光量だけを減らす。ゲーム起動・撮影・GPU計測は行わず、修正後の壁の明るさ・屋根色・前景の光の玉の目視確認はClaudeの再撮影待ち。

## 2周目（夕方の光と色）

目標Bと `C:/Users/sanak/Desktop/Metroplex/out/keyart_compare_r1.jpg`（上が目標、下が1周目）を確認。以下が2周目の値。下の「1周目の実装記録」は変更前の記録として残す。

| 対象 | 2周目の値・実装箇所 |
|---|---|
| 夕方プリセット | `engine/graphics/look_grade.h`。lift RGB (.015,.014,.020)、gamma係数 (.080,.065,.040)、gain (1.070,1.025,.980)、彩度 .86、コントラスト .88、追加露出 1.45。昼の追加露出は1 |
| 露出の適用 | `engine/graphics/dx12/dx12_renderer.cpp`。既存のlook強度で補間し、ACES前の線形HDRへ乗算。撮影JSONの既定強度 .75、18:00／18:10で実効1.3375倍（+0.420 EV）、18:20で約1.3366倍。情報表示等では既存のlook無効化条件に従う |
| 草 | `shaders/sun_shadow.hlsli`。季節色の後、草マスク×夕方係数×.42で `輝度×(.98,1,1.08)` へ寄せる。材質キャッシュの後に適用する地形と、同じ関数を使う敷地の芝が対象。庭とアスファルトの色を分ける |
| 空 | `shaders/atmosphere.h`。夕方の地平色は反太陽側 (.32,.16,.22)〜太陽側 (1.05,.34,.085)、ピンクは (.22,.15,.27)〜(.55,.235,.26)、上空は紺 (.035,.055,.13)。ray.y=0〜.10で地平からピンク、.07〜.30で紺へ遷移。既存twilight×夕方側×.88で混合。`optics_sky.hlsli` の虹や暈の加算ではなく、可視空・空LUT・水面反射に共通する空の基底色を変更 |
| 雲 | `shaders/cinematic.hlsli`。夕方の雲色 (.86,.45,.30)→(.58,.28,.29)。既存twilight×.65で混ぜ、空に落ち着いたピンクを残す |
| 遠景の霞 | `shaders/post_process.hlsl`。600〜2400 mで暖灰 (.43,.34,.32)→青 (.19,.27,.43)。エアロゾルへ最大68%混合し、遠景の地平空気色も (.18,.25,.41) へ最大72%寄せる。既存の距離・高さ依存、atmosphereStrength、雨での減衰を使用 |
| 窓の点灯率 | `shaders/night_window.hlsli`。18:00〜18:20の共通部屋率を36%（用途別・近景密度の既定1のとき）。夜への移行で従来の用途別点灯率へ戻る。遠方は既存の面積平均で積分 |
| 窓の色 | 同ファイル。夕方は住宅・商業・その他で電球色86%／暖白12%／寒色2%、オフィスは78%／20%／2%。電球色の線形RGBは (1,.29,.045)〜(1,.49,.14)、暖白 (1,.86,.66)。遠景の平均色も同じ分布から計算 |
| 街灯の光だまり | `shaders/basic.hlsl` の道路拡散光と `shaders/post_process.hlsl` の局所灯受光を夕方に最大1.30倍。既存の街灯位置・色・遮蔽を使用 |
| 屋根パレット | `shaders/building_palette.hlsli`。64通りの配置seedを `(seed*37+17)&63` で重複なく並べ替え、灰黒34／スレート16／赤茶6／青緑4／錆茶4（暗色78.125%、赤茶9.375%、青緑6.25%、錆茶6.25%）。RGB乗数は順に (.72,.73,.75)、(.83,.86,.90)、(1.55,.68,.48)、(.48,1.12,1.18)、(1.48,.88,.45)。暗い元の瓦色にも少数色が出るようチャンネル差を拡大 |

草・窓・道路の夕方係数は `smoothstep(.35,.70,nightFactor) * (1-smoothstep(.90,1,nightFactor)) * smoothstep(.45,.55,正規化時刻)`。18:00〜18:20は1、完全な夜と朝は0。空には既存の空用twilightを使う。ティルトシフトの帯位置・幅・強度と撮影JSONは変更せず、引き続きルート `look` で調整できる。

2周目の確認結果:

- `build.bat build`: 終了コード0。製品シェーダー、C++、実行ファイルのリンク、Web UI配置検証まで完了。依存ソースは `C:/Users/sanak/Desktop/Metroplex/build/web-ui-release/_deps` を利用し、FetchContentはオフライン。ログ: `out/k2/product-r2.log`。
- `build.bat test-related "visual_inspector|color_space|procgen_building|authored_texture|growable_presentation|terrain_visualization|terrain_render_staging|vehicle_headlights"`: 選択された既存CPUテスト8/8成功（色空間、描画設定、procgen建物、材質2件、growable表示、地形可視化、地形描画ステージング）。車両灯の名前に一致するCTest登録はなく、実行対象は上記8件。ログ: `out/k2/related-r2.log`。テスト中は指定のエラーダイアログ監視を起動し、検出なし。
- `git -c filter.lfs.required=false -c filter.lfs.process= -c filter.lfs.clean= diff --check`: 成功。新規テスト・ゲーム起動・撮影・コミットなし。

主な行番号: プリセット `engine/graphics/look_grade.h:22`、露出適用 `engine/graphics/dx12/dx12_renderer.cpp:12283`、草 `shaders/sun_shadow.hlsli:58`、空 `shaders/atmosphere.h:109`、雲 `shaders/cinematic.hlsli:296`、霞 `shaders/post_process.hlsl:1484`、窓の色／点灯率 `shaders/night_window.hlsli:15`／`:30`、屋根 `shaders/building_palette.hlsli:13`、街灯 `shaders/basic.hlsl:1515`／`shaders/post_process.hlsl:1323`。

未確認・適用範囲: ゲーム起動／撮影／GPU計測は行わず、K1の新構図での実際の明るさ・空・点灯数はClaudeの再撮影待ち。36%は共通の部屋スケジュールの値で、専用住宅・店舗の営業時間／回路、遠景プロキシの点灯率には強制適用しない。屋根の割合は64種が均等に現れる場合で、実際の街のseed分布や元のspec色に依存する。テクスチャ付き面・材質タグのない旧建物・遠景プロキシへのパレット追加は今回も対象外。

## 1周目の実装記録

## 色補正

`engine/graphics/look_grade.h` の2プリセットをCPUで補間し、`shaders/post_process.hlsl` のトーンマップ後・表示エンコード前に適用する。追加LUT／テクスチャ／パスはない。

| プリセット | lift RGB | gamma係数 RGB | gain RGB | 彩度 | コントラスト |
|---|---|---|---|---|---|
| 昼・標準 | .012, .011, .008 | .035, .025, .005 | 1.025, 1.008, .975 | .90 | .92 |
| 夕方 | .009, .008, .014 | .055, .022, −.010 | 1.065, 1.015, .945 | .88 | .90 |

gammaは指数ではなく、`x += gamma * 4*x*(1-x)` の安価な中間調カーブ。liftは `lift*(1-x)^2`、コントラストの支点は .18。RGB gainが色温度、liftが影の色を兼ねる。夕方は暖かい中間調とわずかに紺寄りの暗部を組み合わせる。既存の空・太陽の橙〜紺の変化を使う。

`e = sin((hour-6)*pi/12)` とし、夕方の混合率は `(1-smoothstep(.02,.55,e))*smoothstep(-.32,-.08,e)`。朝にも同じ遷移を使う。適用強度は `lookGradeStrength * (1-smoothstep(.90,1,nightFactor))`。完全な夜には追加補正が消え、既存の夜の色調・bloom設定を保つ。smartColorFilterの重複を適用強度に応じて抑える。既存の露出／コントラスト／彩度／色温度／写真モードの設定は引き続き効く。

## K1が使う設定

`engine/graphics/visual_tuning_schema.h` に以下を追加。通常の描画設定として編集・保存できる。

| キー | 既定 | 範囲・意味 |
|---|---|---|
| `lookGradeStrength` | .75 | 0〜1。0で新しいグレーディングを無効化 |
| `tiltShift` | 1 | 0/1（撮影JSONではfalse/trueも可） |
| `tiltShiftStrength` | .12 | 0〜1。最大ぼけ半径 = 8 × 強さ、1080p基準 |
| `tiltShiftCenter` | .52 | 画面上端0〜下端1 |
| `tiltShiftWidth` | .36 | .05〜1。合焦する帯全体の画面高に対する幅 |

撮影JSONの**ルート**に `look` を置く。1つの起動／撮影シーケンス内で共通の値。時刻による色補正は各フレームで自動更新する。

```json
{
  "look": {
    "lookGradeStrength": 0.75,
    "tiltShift": true,
    "tiltShiftStrength": 0.85,
    "tiltShiftCenter": 0.52,
    "tiltShiftWidth": 0.36
  }
}
```

`scripts/capture_scene.py` と `scripts/capture_city_new200k.ps1` はこの形式を読み、撮影用の隔離プロファイルに反映する。K1の専用撮影処理では、起動前に次を実行し、同じprofileをLOCALAPPDATAに指定する。

```powershell
python3 scripts/capture_look.py path/to/capture.json --profile out/key-art/profile
```

Pythonからは `from capture_look import write_capture_look`、`write_capture_look(profile, recipe)`。出力は `<profile>/Metroplex/visual_inspector.ini`。無関係な既存の描画設定は保持し、キーの誤記・非有限値・範囲外を拒否する。新しい設定を反映する場合は撮影キャッシュを更新する。

帯の外側は画面高の .25 の幅で滑らかにぼかす。既存DoF用の描画先と合成を再利用する。深度DoFを同時に使うと両者の大きいぼけ半径が優先されるため、**中央帯を明確に合焦させる撮影では `photo_dof:false` を推奨**する。ティルトシフトだけなら強さ .25 未満は8タップ、以上は32タップ。既存の深度DoF併用時は128タップを維持する。合焦帯内部の不要なサンプルを省く。

通常プレイでは透視投影かつ、カメラの注視点からの高さ35〜100 mで徐々に有効化する。情報表示・地下・デバッグ・MVのクロマキーと負の焦点距離による診断では無効。正投影の地図では使わない。

## 屋根・外壁

`shaders/building_palette.hlsli` で、既存の建物ごとの6 bit seedを整数hashし、specの色にRGBを乗算する。配置時に全ての面へ渡される同じseedを使うため、カメラや時間で色が変わらない。仕様JSONは置き換えない。

- 屋根: 灰黒52%、スレート24%、赤茶9%、青緑7%、錆茶8%の選択閾値。RGB乗数は順に (.72,.73,.74)、(.83,.86,.88)、(1.15,.77,.65)、(.66,.97,.96)、(1.08,.83,.62)。
- 壁: ベージュ42%、灰白32%、薄茶18%、白8%。RGB乗数は (1.02,.97,.86)、(.94,.96,.95)、(.91,.83,.72)、(1.04,1.04,1.02)。屋根と壁の選択は建物ごとに整合する。
- 上記に .90〜1.08 の安定した明度差を掛ける。有限のseedなので実際の棟数比は閾値と完全一致しない。
- 対象は不透明・非発光・テクスチャなしのprocgen壁／屋根タグ。窓・ガラス・看板・trim・設備・テクスチャ面は除外する。
- `asset_preview.cpp` で `roof-metal` を汎用屋根クラスへ分離し、設備の `metal` を巻き込まない。金属の粗さ・反射率は元の材質値を使う。既存の材質メタデータ契約テストも、この分類変更に合わせて期待クラスをRoofへ更新した。画像・色・形を固定するテストは追加していない。

古い材質タグなし建物・テクスチャ主体の建物・街区をまとめた遠景プロキシには、新しい屋根／壁パレットを追加しない。目標の構図に使う新しいspecはタグ付き描画が対象。

## 霞・窓

既存の空気遠近に、夕方の低い街の霞を追加する。250〜1600 mで増え、高さ500 mの指数減衰。量は夕方混合率 × 既存atmosphereStrength × .24。エアロゾルを暖色 (.47,.32,.25) に最大42%寄せ、雨では弱める。既存の `atmosphereStrength` と距離帯別設定で全体を調整できる。

`night_window.hlsli` の共通点灯率はnightFactor .08で約30%から始め、.70までに従来の用途別夜間率（住宅62%、商業68%、オフィス64%、その他55%）へ増やす。昼の8%は発光強度nightFactorで消える。既存の用途別密度倍率、部屋ごとの明暗、色、夜間の窓強度／看板／bloomは保持する。個別店舗の営業時間や専用の住宅・店舗回路は既存の仕組みを使う。

## 性能と確認

グレーディングはフル画面の既存パス内の数十程度の算術演算とdotのみ。追加テクスチャ読出し・VRAM・drawは0。7530U・中画質1080pで増分 .1〜.25 ms程度を想定するが、**実測していないため0.3 ms以内の達成は未確認**。

帯ぼけは別予算。既存の準備パス＋半解像度gatherを2 draw使い、DoF描画先を共用する。従来は遅延確保される描画先で、帯ぼけだけを有効にした場合の増分は1080pで約24 MiB、4Kで約95 MiB。DoF併用で二重には増えない。設定ONの間は高さで非表示になっても保持し、境界でのGPU待ち・再確保を避ける。追加GPU時間は数分の1〜数msの幅を見込み、構図・解像度・DoF併用に依存する。通常の .12 は小半径＋8タップ＋合焦帯の省略で抑える。ゲーム起動禁止のため、実測と目視の受入はClaudeのK1世界で行う。

実装位置（このworktreeでの行番号）:

| 内容 | 位置 |
|---|---|
| 昼／夕方プリセット・時刻補間 | `engine/graphics/look_grade.h:19`, `:35` |
| GPU定数・夜へのフェード・高さ制限 | `engine/graphics/dx12/dx12_renderer.cpp:12355`, `:12370` |
| 共用DoFバッファの確保 | `engine/graphics/dx12/dx12_renderer.cpp:872` |
| グレーディング適用 | `shaders/post_process.hlsl:1805` |
| 帯ぼけCoC・サンプル数 | `shaders/post_process.hlsl:1596`, `:1658` |
| 夕方の霞 | `shaders/post_process.hlsl:1466` |
| 屋根／壁パレット・除外条件 | `shaders/building_palette.hlsli:6`, `shaders/basic.hlsl:2832` |
| 屋根金属と設備金属の分離 | `engine/graphics/asset_preview.cpp:182` |
| 点灯率 | `shaders/night_window.hlsli:21` |
| 描画設定キー・値域・既定 | `engine/graphics/visual_tuning_schema.h:156` |
| 撮影JSON→プロファイル | `scripts/capture_look.py:23`, `:42` |
| 既存撮影への接続 | `scripts/capture_scene.py:102`, `:188`, `scripts/capture_city_new200k.ps1:73` |
| 材質メタデータ契約の更新 | `tests/authored_texture_transport_tests.cpp:130` |

検証:

- `build.bat build`: C++、製品の全シェーダー、BC7変換、リンク、Web UI配置検証まで通過。依存ソース・texconv・BC7キャッシュは指定の本体buildから利用した。最終ログは `out/k2/product-final.log`。
- `build.bat test-related "visual_inspector|color_space|procgen_building|authored_texture|growable_presentation"`: 6/6通過。ログは `out/k2/related.log`。テスト実行中はエラーダイアログ監視を起動し、検出なし。
- `python3 -m unittest discover -s tests -p capture_scene_tests.py`: 5/5通過。
- 撮影lookの補助検証: 有効値の保存、既存キー保持、無設定時の無変更、誤記／真偽値の誤用／非有限値／範囲外の拒否を確認。CLIの出力も確認した。
- 製品ビルド内の既存Web UI検査: 54ファイル・309テスト通過。
- 指定のLFS無効化オプション付き `git diff --check`: 通過。

ゲームの起動・撮影・GPU時間の実測・全CTestの実行は行っていない。K1の構図での見た目、0.3 msの実測、タグなし旧建物／遠景プロキシへのパレット追加、同一起動中のショット別look切替は今回の未対応・未確認事項。
