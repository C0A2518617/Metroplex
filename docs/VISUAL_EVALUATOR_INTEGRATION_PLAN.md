# Metroplex × Visual Evaluator 改善案

作成日: 2026-09-30。対象は `C:/Users/toru3700X/Desktop/Metroplex` と `C:/Users/toru3700X/Desktop/GeminiEvaluator`、ローカルサイト `http://127.0.0.1:8765/`。今回は設計案であり、撮影・Gemini呼び出し・製品コード変更は行っていない。シャットダウンと履歴の追加は対象外。

## 現状と開発上の詰まり

- Metroplexの `scripts/capture_city_200k.ps1` は `web-ui-release` 実行ファイルで街を撮り、PNGと撮影条件・実行ファイルSHA256を保存する。`scripts/capture_visual_matrix.ps1` は保存都市の距離×昼夜雨の9条件を撮れる。`scripts/measure_saved_city.ps1` は実行ファイル・シェーダー・保存都市のハッシュを持つ。ただし各スクリプトの画像名・メタデータ形式・準備完了判定は統一されていない。撮影結果からEvaluatorへは手で画像を選び直す。
- Evaluatorの `static/app.js` は画像のラベル付け・並び替え・Before/After・参照画像に対応する。`prompts.py` は観察と推測を分け、優先度と具体的改善を要求する。`server.py` は最大8枚の現行評価、Before/After各4枚を受け取る。ただし画像の撮影条件は受信しておらず、比較の一致は説明文で促すだけ。現行ブラウザ処理は、長辺2048画素超または4MB以上の画像をJPEGへ変換するので、窓枠・電線・道路標示などの細部に圧縮差が入る。
- 評価結果はMarkdown中心。画像上の位置、比較した条件、開発タスクの状態を機械的に検査・転記する形式がない。AIの見た目の所見と、CTest・FPS・GPU時間の証拠も別々に見に行く必要がある。

## 共通の受け渡し形式: Visual Bundle v1

Metroplexが**一つの新規出力ディレクトリ**へ `manifest.json`、評価用PNG、必要なら別計測の `performance.json` を保存する。EvaluatorはディレクトリまたはZIPをユーザーが選んで取り込む。サーバーが任意の絶対パスを受け取ってファイルを読む方式にはしない。取込時に拡張子・実体形式・画像サイズ・SHA256・相対パスの安全性を検証し、Geminiへの送信は「評価する」操作時だけ行う。

最小契約例。ハッシュと実値は撮影時に埋める。

~~~json
{
  "schema_version": 1,
  "build": {
    "preset": "web-ui-release",
    "commit": "<git revision>",
    "dirty": true,
    "exe_sha256": "<sha256>",
    "shader_sha256": {"basic_ps.cso": "<sha256>"},
    "assets_manifest_sha256": "<sha256>"
  },
  "scene": {
    "scene_key": "regional-200k-seed-200000",
    "save_sha256": null,
    "seed": 200000,
    "population": 200000,
    "terrain": "flat"
  },
  "images": [
    {
      "id": "street-day",
      "pair_key": "street-day",
      "file": "street-day.png",
      "sha256": "<sha256>",
      "width": 1920,
      "height": 1080,
      "view": "Street",
      "hour": 12.0,
      "weather": "clear",
      "quality": "High",
      "camera": {"x": 0, "z": 0, "height": 100, "yaw": 0, "pitch": 0},
      "visual_inspector": {},
      "readiness": {"scene": true, "road_actors": true}
    }
  ]
}
~~~

座標は例示値。撮影スクリプトは実際に使ったカメラ値を書く。`pair_key` はBefore/Afterで同じ画角を指す。比較時は `pair_key`、都市・セーブまたはseed、時刻、天候、解像度、カメラ、画質、Inspector設定を照合する。実行ファイル・シェーダー・アセットのハッシュは変更の証拠として表示し、一致条件にはしない。都市や設定を意図的に変える比較は、警告と変更理由を付けて続行できる。

PNGはGPUからの画像を**画素値を変えず**に保存する。現在のネイティブ撮影がBMPなら一時ファイルからPNGへ可逆変換し、出力BundleではPNGを正本にする。プレビューのJPEG/WebPは別ファイル扱いにし、評価入力のPNGとハッシュを保持する。UIだけのPNGと実GPUシーンを `capture_source` で区別する。撮影によるフレーム時間と通常プレイの性能計測も区別する。

## Metroplex側の変更

|優先|実装箇所|変更と完了条件|
|---|---|---|
|P0|新 `scripts/capture_evaluator_bundle.ps1`、既存PNG変換入口|既存の200K撮影・保存都市撮影を呼び、Hero / Street / Rail / Dense / Suburb / Overview / Nightから最大8枚を新規ディレクトリへPNG出力。表示名はネイティブ視点IDへ明示的に対応付ける（例: Dense→`rooftops`、Suburb→`residential`）。失敗・準備未完了・欠落画像でBundle完成を宣言しない。`web-ui-release`のビルド結果を使用し、必要なビルドは撮影セットの最初に一回だけ行う。|
|P0|Bundle manifest生成・検証|画像寸法・ハッシュ、seedまたは保存都市SHA、時刻・天候・カメラ・画質・Inspector値、exe・shader・asset manifestのSHAを記録。生成後に全ファイルを読み直して検証。撮影コマンドと実際の設定が異なる場合は止める。|
|P1|固定撮影プリセット|近景・俯瞰・駅・郊外・夜・非平坦地形を名前付きプリセットにする。差分撮影は保存都市とカメラ設定を使い回し、前後4組までに絞る。選んだプリセットの版もmanifestへ記録。|
|P1|別計測の性能出力| `run_ui_soak.ps1` / 保存都市計測からFPS、p95、GPU時間、品質、解像度、GPU名、計測中の人口・速度・カメラ状態を `performance.json` にまとめる。撮影だけのフレーム時間をプレイ性能と呼ばない。|
|P2|評価結果の取込入口|Evaluatorが返す `issues.json` を `out/` の対象Bundleに紐付けて読み、画像ID・位置・優先度・修正完了条件を開発者向けMarkdown/CSVへ変換。候補ソースファイルは推測として扱い、自動コード変更はしない。|

## Evaluator側の変更

|優先|実装箇所|変更と完了条件|
|---|---|---|
|P0|`server.py` のBundle検証、`static/app.js` の取込UI|manifest＋PNGのディレクトリ/ZIP取込。画像名・ラベル・条件を自動入力し、現行の手動追加も維持。最大8枚/比較各4枚、1枚20MB・合計80MBの制約を表示・検証。ZIP展開後の総容量とファイル数も制限する。画像はローカルからアップロードし、任意のサーバー側パスを読まない。|
|P0|比較条件の照合|Before/Afterを `pair_key` で対にし、画角・時刻・天候・品質・Inspector等を項目ごとに表示。一致なら評価可能、差分があれば明示警告。ペア欠落も表示し、ラベル順だけで対応付けない。|
|P0|原画像とプレビューの分離|表示には縮小プレビューを使い、評価APIには元PNGを送る。必要なサイズ縮小は明示し、画像サイズ・形式・変更の有無を表示。現行 `shrinkImage` の4MB基準による暗黙のJPEG化を止め、細部比較の再現性を確保。|
|P1|比較ビュー|対応する2枚の同期拡大、ワイプまたは左右表示、100%表示、差分強調。線や窓を確認できるよう、位置の同期とズーム状態を保持する。画素差だけで美観の合否は決めない。|
|P1|`prompts.py` と `server.py` の結果契約|現行のMarkdown所見に加え、各指摘を `issues.json` へ構造化。`issue_id`、画像ID、正規化領域、Observed/Inference、確信度、P0–P2、実装候補、改善案、修正後の確認条件を持つ。モデル出力をサーバーで検証し、無効な項目は表示して人が直せるようにする。|
|P1|画像への指摘表示とエクスポート|画面上に矩形/ピンを表示し、画像・指摘を相互に選択。`manifest.json`、Markdown、`issues.json` を一括で書き出し、Metroplexの修正作業へ持ち帰れるようにする。|
|P2|根拠パネル|別計測のFPS/GPU時間、ビルド・テスト結果を画像評価の横へ表示。AIには入力した条件だけを渡し、画面から分からない性能・因果を推測させない。|

## 実装順と受け入れ基準

1. **接続の最小形**: Metroplexで4視点のPNG＋manifestを生成し、Evaluatorへ取り込む。ファイル名・ラベル・条件・SHAが一致し、手入力なしで画像が並ぶ。既存の手動評価も使える。
2. **差分の信頼性**: 4組のBefore/Afterを取り込み、一致する条件だけを自動ペア化する。時刻またはカメラを1項目変えた負の例は警告し、理由なしには「純粋な見た目の改善」と表示しない。
3. **修正へ返す**: Gemini出力から位置付き指摘を編集・書き出し、Metroplex側で画像ID・優先度・確認条件をそのまま読める。誤った推測は人が消せる。
4. **性能を加える**: 別計測の証拠を添え、見た目の改善・GPU負荷・CTestを同じ変更単位で確認する。画質とテスト合格を同じ点数へ混ぜない。

検証には同一都市・同一カメラの昼夜PNG、意図的に時刻を変えた不一致ペア、破損manifest、画像SHA不一致、サイズ超過、パス逸脱、UIだけの画像を用意する。Geminiの応答内容が揺れても、取込・照合・エクスポートの結果は決定的にする。最終確認は実画像を人の目で行う。
