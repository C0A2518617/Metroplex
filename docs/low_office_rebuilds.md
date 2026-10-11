# 低密度オフィス4棟の再制作

2026-10-10。基準 `245212b7074e130a2660f1a47e6f5defc88bf720`、作業ブランチ `codex/systems-visibility-review`。

対象は22 Startup Studio、23 Civic Accountants、24 Design House、57 Neighbourhood Clinic。
同じUUIDとゲーム上のOffice/Low分類を保ち、今回の完成敷地を公開revision 2で追加する。
旧revision 1は元の生成経路から互換カタログへ保持する。既存セーブを新しい敷地へ自動的に広げない。
住宅・工業の生成器、旧archive、テクスチャ、経済モデル、駅は変更対象外。

## 制作ブリーフと参照

[制作教科書](make_building.md)、[実装](make_building_implementation.md)、[事例](make_building_cases.md)、
[テンプレート](make_building_templates.md)に従う。品質比較対象はID44 Two Tone Townhouseの原寸の開口、
玄関と外構の連続性、設備支持、共有プロップの扱い。外形を住宅44へ似せる目的ではない。
この基準版にはルート`AGENTS.md`と`.agents/skills`が存在しない。

今回は新しい添付写真も実在建築の観測資料も使用していない。年代感、平面、寸法、背面、設備位置は
すべてゲーム用の設計仮定であり、特定建物の実測・再現や建築法規への適合を主張しない。

|ID|用途と外観の設計意図|編集元|
|---|---|---|
|22|現代の小さな制作・ソフトウェア事務所。縦の金属外装と大きな窓、奥行きのある入口|[pair A](../engine/assets/office_pair_a.cpp)|
|23|長く使われる地域の会計事務所。落ち着いた壁面と反復窓、控えめな事務所看板|[pair A](../engine/assets/office_pair_a.cpp)|
|24|素材と採光を見せる設計事務所。屋根の高低差、木の外装、深い玄関|[pair B](../engine/assets/office_pair_b.cpp)|
|57|通りから入口が分かる平屋クリニック。広い庇、待合側の窓と診察側のプライバシー|[pair B](../engine/assets/office_pair_b.cpp)|

各棟の実寸・通路・小物座標は[pair A記録](office-pair-a-2026-10-10.md)と[pair B記録](office-pair-b-2026-10-10.md)に記す。
形を作り分けたうえで、庇、開口、基礎、樋、室外機の台・配管、郵便受け、駐輪と境界を付ける。

## 統合契約

- 1単位=1m、Y上、+Z道路。完成敷地は原寸scale1で、自然成長も直接建築も不足する敷地へ縮小しない。
- `low_office_rebuilds.h`から共通の`photo_building_sites`の完成敷地契約へ登録する。
  この既存名称は住宅への用途変更を意味しない。Office用途を明示し、価格と支払は既存の直接建築正本を使う。
- 同期、非同期、ゴースト、ギャラリーの小物は`photo_detached_lot`の共有plannerを使う。
  自転車・鉢は`residential_props`の既存形状。名前が住宅向けでも形状は複製しない。
  本体と同じ支持高を使い、敷地全体の境界・地形サンプル検査に失敗した小物は省略する。
- 外壁、屋根、建具と、ガラス・設備・発光・舗装を別材質とする。配色は棟ごとの重み付き組合せで、
  保存seedにより決定。ガラス・設備へ建物色を一括乗算しない。Farにも解決済み素材を渡す。
- 公開revision 1を新規建築カタログへ再露出しない。既存セーブは旧形状、旧配色、旧敷地、旧scaleを維持する。
- 新しい医療・商売・交通機能は追加しない。クリニックの見た目でもゲーム上はOfficeのまま。
- 通路検査は外部の道路境界→玄関前/前室、および外部設備通路を対象とする。
  ID24/57のガラス引戸は閉じた外観で、検査の終点は戸前。ID22/23の隠れた上階内部・階段は制作範囲外。
  全館の室内移動や戸の開閉を検証したとは扱わない。

## 検査・画像・受け入れ

実モデルの完成敷地メッシュをproduction経路から書き出し、Blender 4.3.2 / Cycles CPUで撮影する。
昼の正面・斜め・背面・左右・屋根・通り目線、同方向の夜景、Near/Compact/Farを比較する。
配色の一覧は本体のみであり、完成敷地の標準画像とは明示して分ける。旧版比較も旧セーブを復元した
production配置を使用し、新旧の外接範囲の合併でカメラを固定する。画像生成AIは使用しない。

初回の実画素確認で、24/57の玄関床と通路の重複面が黒く表示されたため、床面を重ならない区画へ
分割した。22/23の笠木・階間水切り・天井支持デッキも外壁との同一平面の重複を解消した。
側面・Compactの独立レビューで、薄い壁の端面が既存LOD規則で省略される角の隙間を発見した。
対象4棟の壁と笠木の厚み・接合を調整し、窓枠jambには既存のローカル正面指定を追加した。
共通rendererの省略規則は変更しない。
この確認は「描画できた」だけで完了せず、実画素の指摘→モデル修正→再出力→再撮影まで行う。

旧形状の既存テストは対象4棟のrevision 1へ解決して従来の厳密なassertを維持し、
新版の動線・敷地・保存・production LODは新しい`metroplex_low_office_review`で検査する。
既存の自然選択fixtureは新しい完成敷地を収容できる寸法へ更新する。
Linuxの`web-ui-release`構成によるCPU検査とBlender Cycles画像はWindows/DX12の本番検証と別の証拠である。
対象機でのガラス・影・LOD遷移、都市全体のGPU性能、既存の頂点破損や未解決試験は今回の成功扱いにしない。


### 再現手順

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_low_office_review -j4
build/web-ui-release/bin/metroplex_low_office_review assets_source out/visual-reviews/low-offices
python3 scripts/review_low_offices.py --reuse-exports --comparison --palettes --samples 32
python3 scripts/review_low_offices.py --reuse-exports --comparison --before --samples 32 --views front three-quarter rear
ctest --test-dir build/web-ui-release --output-on-failure -j4
```

Linux環境ではCMake/Ninjaを`/tmp/metroplex-build-tools`へ用意してPATH/PYTHONPATHへ追加した。
建物用テクスチャ138件はGit LFSから実体を取得し、render前にポインタでないことを確認する。
その他の未取得LFS資産とmetric-onlyフォントの条件は基準比較にも同じく適用する。
正式構成名は`web-ui-release`。Linuxの全targetビルドはWindows専用`metroplex`と
`metroplex_render_benchmark`の`Windows.h`で停止する。CPU用ライブラリ・各試験・review実行形式は生成できる。
クラウドから`evaluate`系bat、`tools/visual_review/check.bat`、ローカルGemini APIは呼び出していない。


### 保存互換の基準照合

基準コミットを別checkoutへ展開し、同じGCC 14.2とテクスチャ条件で比較した。
現在の91カタログと取得可能な旧revision 1を含む基準127レコードのdocument hash・
各頂点フィールドを対象にしたNear preview hashが、最終実装でもすべて一致した。
増分は対象4棟のrevision 2のみ（計131レコード）。これは文書と単体previewの不変性の証拠であり、
都市全体のGPUバッファや本番描画の不変性を証明するものではない。


### 最終テスト結果

|同一Linux/GCC・LFS条件|総数|成功|失敗|未実行|
|---|---:|---:|---:|---:|
|基準245212b|184|167|16|1|
|今回の最終変更後|185|168|16|1|

**新規失敗0件**。低密度オフィス専用検査を含む、配置・有料直接建築・asset command・
保存・LOD・支持・住宅回帰の関連27件はすべて成功。
初回の集約では旧敷地寸法の自然選択fixture 2件と旧版taxonomy fixture 1件が失敗したが、
旧版の厳密な形状assertを保存しながら更新し、最終集約で成功した。
[基準・初回・最終結果の比較](visual-reviews/low-offices-2026-10-10/test-comparison.json)と
[最終CTestログ](visual-reviews/low-offices-2026-10-10/ctest-final.log)を保存する。

残る16失敗は駅9件、asset catalog、asset payload、building detail、parcel dressing worker、
集約`metroplex_tests`、asset station train、industrial rebuild review。
1未実行はWindows実行形式を必要とするdemo transfer executable validate。
失敗を解決済みとは扱わず、[基準の個別理由](visual-reviews/low-offices-2026-10-10/baseline-failures.json)を残す。
集約実行で既存レビューが住宅archive 13件を書き直す副作用は、対象外ファイルを元に戻して除外した。

|ID|完成敷地(m)|Near本体頂点|Compact本体頂点|Far本体頂点|配色数|
|---|---|---:|---:|---:|---:|
|22|12×14|6744|3264|3984|2|
|23|14×16|7764|3524|4284|2|
|24|12×14|4920|3160|3648|3|
|57|14×16|4320|2600|3024|3|

頂点数は本体の完成敷地を含む。共有の自転車・鉢はNear/Compact画像に追加され、Farでは省略される。
Farは別の簡略形状であり、Compactの薄板面削減後より頂点数が少ないという契約ではない。
この単体予算の確認から都市全体のGPU性能を推定しない。


### 確認画像

[4棟の一覧](visual-reviews/low-offices-2026-10-10/low-offices-overview.jpg)と
[撮影・実画素レビュー記録](visual-reviews/low-offices-2026-10-10/CPU_REVIEW.md)を参照。
最終画像70枚は実メッシュ由来の1000×1000画像。Gitには品質94のJPEGとして保存し、
原PNGとJPEGのSHA256、入力メッシュのSHA256、カメラ・照明・配色・サンプル数・生成ソースを添付する。
昼夜は同一の位置・向き・画角を使い、夜は照明条件だけを変更する。
Near/Compact/Farも同一カメラ。旧revision 1との比較12枚もカメラ条件を照合する。
初回の不具合調査画像4枚は4 samplesの別資料であり、32 samplesの最終画像と混同しない。

建設途中の確認はproductionメッシュの段階差と完成状態との差を検査する。大きな敷地では既存クレーンが
全体の最大高さを支配するので、外接高さが単調に上昇することは要求しない。
ガラスの透過、影、夜間露出、実際のLOD遷移とUI操作はWindows/DX12の対象機で追加確認が必要。
この変更は既存の頂点破損・未解決テスト・都市全体のGPU性能・masterの合格を解決したとは主張しない。


CPU画像の看板文字には、既存nativeの正面U反転とCPUの座標・カメラ規約の差により左右反転が見える。
元の看板テクスチャは正方向であり、書き出されたUVをそのまま使用したCPU画像である。
画像だけを反転・修整して実装の証拠にはせず、文字の可読性・向きの受け入れはWindows/DX12へ残す。
この制限は形状・支持・動線のレビュー結果とは区別する。
