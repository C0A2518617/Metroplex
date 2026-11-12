# キーアート K2: 光・色・帯ぼけ（2026-11-12）

目標Bの画像を確認し、固定の1 km世界を100〜200 mから斜めに見る構図に向けて実装した。ゲーム起動・撮影・コミットは行わない。K1のapp／世界構築とK3の仕様JSONは変更しない。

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
