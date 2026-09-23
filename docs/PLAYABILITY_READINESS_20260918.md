# 性能・継続プレイ・初回導線の確認（2026-09-18）

> 後続更新：本書は初回の測定記録です。人口投入・工期短縮を撤去した通常新規都市、初回案内完走、建設/撤去/Undo、自然成長・経営の後続結果は [体験1–3の実装・受入記録](EXPERIENCE_1_3_20260918.md) を参照してください。本書の旧probeの制約を後続版へそのまま適用しないこと。

ビジュアル改造を区切った後の、非美術の出荷前確認。既存のセーブ・設定には触れず、`out/release-readiness-0918/` 内の隔離プロファイルで実行する。Steam公開設定・価格・対応言語の変更は含めない。

## 実行条件と判定の限界

- 必須 `build.bat build`（web-ui-release）成功。
- Ryzen 9 3900X（12C/24T）、RTX 3080、約32 GiB RAM、Windows 11 Pro Insider Preview。最低対象PCではない。
- 負荷試験は1920×1080、初期設定のMedium、VSync OFF、60 FPS上限、要求x10。カメラ移動、画面切替、120秒間隔の保存を含む。ゲーム以外のGPU試験・ビルドは同時実行しない。
- 5万人はCLI既定のRolling地形（generator 3）、20万人は明示した `river-terrace`（V6）。地形が違うため、人口増加だけのA/B比較には使わない。
- フィクスチャ人口は固定の検査都市であり、ゼロから自然成長させた都市ではない。10分完走を数時間の安定性や80M性能の合格へ読み替えない。
- 実行時exe SHA-256は `EC6D8361BC623B7A6D3DBD31C7FA400B578C25B940F1DAAEEC4860D8AE149933`。Git HEAD `827d33e75e1da68fbed86100c2cd84f24f7732b5`、dirty。再現にはGit HEADだけでなく `started.json` の引数・exe・shaderハッシュが必要。

## 10分負荷試験

| 項目 | 5万人／Rolling | 20万人／V6河川 |
| --- | ---: | ---: |
| 記録先 | `soak-50k` | `soak-200k-v6` |
| 結果 | 終了コード0、集計検査PASS | 終了コード0、集計検査PASS |
| 平均FPS | 57.02 | 55.73 |
| 下位1% FPS | 27.34 | 17.92 |
| p99フレーム時間 | 26.60 ms | 30.93 ms |
| 最長フレーム | 207.77 ms | 2265.25 ms |
| 100ms超／500ms超 | 20回／0回 | 24回／1回 |
| 保存成功／要求 | 5／5（失敗0） | 5／5（失敗0） |
| UI readiness喪失 | 0 | 0 |

5万人は要求x10に対して実効ほぼx10。ゲーム本体の後半private bytes傾向は -3.37 MiB/分、WebView子プロセス込みでは +7.78 MiB/分。短いサンプルからリーク無し・完全な頭打ちとは断定しない。`summary.json` の `plateau_candidate` は暫定目安で、販売品質の合否ではない。

5万人の最遅8フレームでは `prepare_draw_ms` が約155–178ms。ログのゾーニング表示生成（約145–159msなど）と整合する。GPU平均は約5.99msであり、まずCPUの表示用メッシュ生成を切り分ける。平均FPSだけを上げて完了としない。

20万人も要求x10の99.98%を処理したが、最長2265.25msフレーム中、`vegetation_population_ms` が2251.44ms。別の306.02msフレームでは `prepare_draw_ms` が254.95msで、ゾーニング生成ログも約229–264ms。GPU平均は6.22ms。**保存・UI接続の検査は通っても、操作中の停止については不合格として残す。**

20万人の本体private bytes後半傾向は +30.15 MiB/分。地形・樹木・描画キャッシュの増加と解放を追う必要があり、この10分ではメモリ安定を証明できない。`process_tree.csv` は起動・終了処理まで含み、20万人では約640秒以降にGPU資源解放後のサンプルが入る。`summary.json` の子プロセス込み全期間の負の傾きを「プレイ中にメモリが減った」と解釈しない。プレイ中の傾向には `app_memory_trends` を使い、WebView込みの厳密な傾向評価は計測区間を揃えて別途実施する。

### 次の性能修正順（後続対応を追記）

1. **後続対応済み**：V6樹木配置を専用ワーカーへ移し、密度・stable ID・LODを維持。同一条件600秒の再試験でメイン側最大2251.44ms→5.52ms、500ms超停止1→0回、保存5/5。[80M動作試験と樹木更新改善の詳細](POPULATION_80M_VEGETATION_20260918.md)。上の表は変更前ベースラインとして残す。
2. **後続対応済み**：ゾーニング表示の約10万セルのメッシュ生成を専用ワーカーへ移し、同期完了待ちを除去。敷地占有・地形・用途指定の世代管理と同期参照との一致を検査。[操作停止・交通更新対策の実測](INTERACTION_HITCH_FIXES_20260918.md)。上表の約296ms停止は変更前の記録。
3. 同一V6・カメラ・速度・品質の10分再測定と80Mの通常／10倍速各120秒は実施済み。交通表示workerはカメラ変更による結果棄却と細密形状の生成時間を後続で対策（上記リンク）。起動／計測／終了区間を分けた長時間メモリ評価、最低PCでの数時間試験は未実施。

本ページの負荷試験は原因候補を得るためのベースライン。後続の樹木修正を含めても、全性能問題の解消や最低動作環境の保証ではない。

再実行例（出力先は必ず新しい空ディレクトリを指定）:

```powershell
.\scripts\run_ui_soak.ps1 -Seconds 600 -Population 50000 -Terrain default -FixedSpeed 10 -Cap60 -OutputRoot out/release-readiness-0918/soak-50k
.\scripts\run_ui_soak.ps1 -Seconds 600 -Population 200000 -Terrain river-terrace -FixedSpeed 10 -Cap60 -OutputRoot out/release-readiness-0918/soak-200k-v6
python3 scripts/summarize_ui_soak.py out/release-readiness-0918/soak-50k
python3 scripts/summarize_ui_soak.py out/release-readiness-0918/soak-200k-v6
```

今回 `run_ui_soak.ps1` に地形選択と開始時の機材・引数・ハッシュ記録を追加。従来の既定flat条件は維持し、V6を試す場合は明示指定する。開始記録を成功記録として扱わず、終了コード・結果ファイル・終了時のexe同一性を確認してから `completed.json` を書く。

## 初回プレイの自動確認と不足

- `run_standard_new_game_acceptance.py`：Easy／Normal／Hardの作成・別プロセスでの再ロードは成功。人口850／1000／1200、鉄道1系統、tutorial complete、ロード前後の状態ハッシュ一致。証拠は `standard-new-game/p1_03_acceptance.{json,log}`。
- **これは自然な初回プレイの合格ではない。** `shipping_probe.cpp` は建設・チュートリアルイベントをAPIから与え、住宅需要を固定し、建設期間を短縮、住民と集落到達人口を明示投入している。サブシステム接続・保存復元の回帰試験であって、通常の資金繰り、移住待ち時間、クリックの分かりやすさの試験ではない。
- UIのTypeScript／JavaScript検査と77テストは成功。物理150%倍率と、未経験者による操作の代替にはしない。
- 実際の調査ボタンは虫眼鏡・ラベル「選択・調査」なのに、日本語チュートリアルだけ旧「疑問符」の案内が残っていた。実ラベルを使う説明へ修正し、英訳と契約テストを追加した。デザイン・アイコン自体は変えていない。
- 修正後の必須 `build.bat build` は全ターゲット成功、staged Web UI検証も成功。exe SHA-256は `A95E769A6661099190B84AF2C596120FF5C90F83835ADD89853F54A6DA95ED5A`。上の10分ベースラインは案内文修正前のexeであり、同じバイナリの試験と偽らない。
- 修正後の関連CTest 10/10 PASS：UI Stage 1、セーブ復旧、Easy／Normal／Hard作成・再ロードの6件、性能統計、Web message contract。今回、全83件を再実行したという意味ではない。

## 実UI建設・保存の確認

修正後exeで以下を実行し、180秒完走・集計検査PASS。保存は2/2成功、失敗0。

```powershell
.\scripts\run_ui_soak.ps1 -Seconds 180 -Population 50000 -Terrain flat -FixedSpeed 10 -Cap60 -ConstructionCycle -OutputRoot out/release-readiness-0918/construction-cycle
python3 scripts/summarize_ui_soak.py out/release-readiness-0918/construction-cycle
ctest --test-dir build/web-ui-release -C Release --output-on-failure -R 'metroplex_(save_recovery_tests|web_message_contract_tests|standard_acceptance_.*|stage1_ui|performance_statistics_tests)$'
```

- 出荷Web UIの固定セレクタを14回、通常のワールド入力経路を12回クリックする自動試験。道路・住宅ゾーン・公共施設・駅・線路の建設、ゾーン撤去、保存・再ロードが全項目成功。道路1セグメント・線路1エッジの増加を検証。
- 保存前／再ロード後の状態ハッシュはいずれも `12635583602314303896`。
- Sandboxの平坦フィクスチャで、建設用の空き領域と操作順が決まった試験。Standardの初見プレイ、自然な都市成長、山地での自由な建設、鉄道の営業黒字化を確認したものではない。
- 10分試験のローテーション後に残った自動保存（50K 3本、200K 3本、計6本）を、修正後の `metroplex_shipping_probe inspect-city` で別プロセスから読み込み成功。人口50,000／200,000、各道路658／1389、本検査での道路・建物重なり0を確認。ロード成功を経済バランス合格にはしない（診断フィクスチャでは現金0の保存もある）。

## 人による初見確認の実施票（未実施）

説明者が操作を先回りしない。新規Standard／Normal、初期設定、通常のチュートリアルを使い、診断用人口投入・Sandbox・資金増額・強制解禁は使わない。

| 課題 | 記録する結果 |
| --- | --- |
| 起動→新規都市／チュートリアルを選ぶ | 完了時刻、迷った画面、ヘルプの必要回数 |
| 道路→住宅→最初の住民 | 実経過時間、資金、接道／供給／需要の理解、進行不能の有無 |
| 問題を調査して原因を見つける | 自力で開けたか、警告と改善方法がつながるか |
| 財政→公共施設→鉄道を開業 | 解禁条件、費用、駅・車庫・路線の接続で止まった箇所 |
| 保存→終了→再起動→続きを遊ぶ | 都市・資金・進捗・路線の保持、ロードに要した時間 |

- [ ] 未経験者5人を目安に上記を実施し、成功／失敗と具体的な迷いを記録（現時点では協力者への連絡も未実施）。
- [ ] 最低対象PCで5万人／20万人を数時間、保存・ロードと操作を含めて確認。
- [ ] 物理ディスプレイ150%倍率で、主要ボタン・建設プレビュー・チュートリアル・ダイアログを操作。
- [ ] WebView2未導入／破損環境の導入・復旧と、native fallbackを正式に支える範囲を確認。

実測値が良くても、これらをチェック済みにしない。
