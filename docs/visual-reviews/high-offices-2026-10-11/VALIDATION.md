# Linux 検査の比較方法

基準は `7adc41f1526fe51efa52b2449bae2a7e35535dfe` の別worktree。
GCC 14.2、`web-ui-release`、metric-only font、建物テクスチャ138件の実体取得を変更後と揃えた。
他カテゴリのLFS素材は未取得のまま。基準186件は169成功・16失敗・1未実行。

最初の完成候補では187件中165成功・21失敗・1未実行となり、新規5失敗を調査した。
`initial-summary.json` / `initial-failures.json` / `initial-test-comparison.json` に失敗を残している。
5件は旧revisionを前提とするfixtureが公開版rev2を読むことで発生した。

- `kansa_building_rebuild_tests`: rev2を公開版として認識し、元のKansa形状検査は保存revision 1を明示する。現在版の自然選択には原寸32×32mの高密度敷地を使う。
- `metropolitan_building_tests`: 旧Metroplex Towerの敷地・形状・自然選択はrevision 1文書から作った旧版カタログで検査する。他の候補も維持して選択競合を残す。
- `parcel_life_dressing_tests`: 元の防水屋根・側壁素材ルートをrevision 1で検査する。
- `photo_detached_review` / `older_neighborhood_review`: 保存済みの固定hashをrevision 1と比較する。

assertや閾値を緩めず、旧形状への検査対象を明示した。現在版10棟は専用production reviewで別途検証する。
関連8試験は上記5件と低・中・高密度office review。最終結果は `final-summary.json`、関連結果は
`final-targeted-ctest.xml`、基準との差分は `test-comparison.json` に保存する。

`catalog_hash.cpp` は全91 IDの全保存revisionについて文書hashとNearメッシュの位置・色・UV・profile・flags・material・index・structural値を検査する。
元154revisionが完全一致し、追加が対象10棟rev2のみであることを `catalog-comparison.json` で確認する。
CTestの住宅reviewが生成する対象外archive13件は、各実行前に保存した内容へ正確に戻す。
高密度の新規projectは復元対象に含めない。

全targetビルドは `-k 0` で残りtargetも進める。Windows専用の `metroplex` と
`metroplex_render_benchmark` はLinuxの `Windows.h` 不在で失敗する。
ビルド終了1・集約CTest終了8を成功とは記録しない。残る16失敗・1未実行は基準と比較する。

CPU画像生成を並行実行しており、テスト所要時間は性能比較に使わない。
Linuxの試験・CPU画像をWindows/DX12本番、都市全体のGPU性能、大量頂点破損の解決、master合格の証拠とはしない。
`evaluate` 系bat、`tools/visual_review/check.bat`、ローカルGemini APIは実行していない。

外装接合・専用負例・32×32m fixtureを含む最終変更後は **187件中170成功・既存16失敗・1未実行、新規失敗0**。
関連8試験も全成功。失敗名・状態だけでなく、失敗16件と未実行1件の全文出力を比較した。
checkoutの絶対パスとログ先頭の日時だけを正規化し、assert値や数値・行順序を保持した結果、
全17件の理由が基準と完全一致した（`failure-reason-comparison.json`）。
最終ビルド開始時から集約終了後まで対象ソースhashは変化していない。

最終実画素の屋上・背面レビューで外向き面の同一平面重複を見つけ、A/B/Cの外装接合を再修正した。
専用reviewには修正後の接合検査と、旧寸法へ戻したときに失敗する負例を追加した。
補助監査 `audit_coplanar_boxes.py` / `final-coplanar-audit.json` は、配列展開後の軸平行・90度回転boxについて、
同じ外向き法線・平面差0.1mm以内・正面積の矩形重複を抽出する。
面から外へ2mmの9点サンプルで局所的に隠れる接合を除外するが、全方向ray・全三角形の交差証明ではない。
A（28/29/34）とC（72/77/78/79）の候補は0。
B（35/47/48）の残候補はY下向きの敷地／lobby基礎底面Y=0、および柱／spandrel底面Y≈0.08mで、
完成敷地・production地形基礎に埋まる下面として分類した。編集文書単独の監査にはproduction地形基礎が含まれない。
この分類を、建物全体の幾何学的無欠陥やWindows表示の証明とは扱わない。
