# 中密度オフィス9棟の再制作

2026-10-11。基準 `4d7dcd1c46076f5cee00d5b0482fba063879777a`、作業ブランチ `codex/systems-visibility-review`。
対象9棟を同じID・UUID・Office/Medium・level 2のまま公開revision 2へ更新する。
旧revision 1は元の生成経路を保存互換カタログへ保持する。低密度22/23/24/57のrevision 2は変更しない。

## 設計と制作範囲

[制作教科書](make_building.md)、[実装](make_building_implementation.md)、[事例](make_building_cases.md)、
[テンプレート](make_building_templates.md)、[低密度制作](low_office_rebuilds.md)、最近の住宅・工業の記録を参照。
ルートのAGENTS.mdと適用対象の `.agents/skills` はこのcheckoutには存在しない。
Two Tone Townhouseと直前の低密度オフィスの、原寸の開口・玄関の奥行き・支持・共有小物を品質基準にした。
ユーザーの新しい添付画像・外部写真は使用していない。年代感、寸法、背面、設備配置はすべてゲーム用の設計仮定であり、
実在建物の観測・実測・法規適合を主張しない。

|ID|名称|外観階数|完成敷地m|形状と用途の読み分け|
|---:|---|---:|---|---|
|25|Metro Business Center|5|16×18|RCの縦テナント、柱型、深い小玄関、屋上設備|
|26|Harbor Offices|4|18×20|古い港湾事務所、茶系外装、床帯、屋上保守外階段|
|27|Crescent Tech|3|20×20|現代の技術事務所、上階が後退する段状テラス|
|42|Split Atrium Offices|4/3|18×18|高さの違う二翼、空に開いた中庭、奥の玄関|
|51|Local Business House|3|11×15|狭い間口の雑居事務所、横の低い入口棟、テナント案内|
|52|Rail Side Studio|4|14×20|細長い制作事務所、別置き外階段、金属の縦線|
|54|Canal Office Block|5|16×16|水辺の中層ビル、小割りの窓とタイル目地、屋上受水槽|
|70|Horizontal Office House|3|22×14|横長の事務所、水平庇、中央入口、横に広い前庭|
|71|Civic L Offices|4|22×20|L字の事務所、中庭を通る玄関、落ち着いた公共的外観|

階数は外観であり、ゲームの容量や価格計算を追加・変更しない。
編集元は `engine/assets/medium_office_a.cpp` / `medium_office_b.cpp` / `medium_office_c.cpp`。
詳細の寸法・動線・内部表現は [A群](medium-office-a-2026-10-11.md)、[B群](medium-office-b-2026-10-11.md)、
[C群](medium-office-c-2026-10-11.md)を参照。内部表現の有無と歩行可能な全館内装は区別する。

## 統合契約

- 1単位=1m、Y上、+Z道路。完成敷地は原寸scale1。自然成長と直接配置の両方で不足敷地へ縮小しない。
- `medium_office_rebuilds.h` から共通 `photo_building_sites` 契約へ登録。名称にphoto/住宅が含まれても用途はOfficeを明示する。
- 既存の価格・支払・保存形式を使う。高密度・駅・経済システムは変更範囲外。
- 自転車と鉢の形状は `residential_props` を再利用し、`photo_detached_lot` の共通plannerに棟ごとの座標と支持高を登録する。
  通常、非同期、ゴースト、撮影は同じ敷地・支持条件を使う。敷地全体の支持や境界検査に失敗した小物は省略する。
- 各棟3配色。建築の外壁・帯・建具だけを組み合わせ、ガラス、発光、設備、舗装を保護する。
  保存seedとUUIDで選択し、カメラ・時刻・LODで再抽選しない。Farへ解決済み素材を引き継ぐ。
- 旧セーブは旧revisionの形・敷地・scale・色を保持する。新規選択に旧版を再露出しない。

## 検証と画像

専用 `metroplex_medium_office_review` はproductionの完成敷地からメッシュを書き出す。
三角形の切断判定による入口の頭上空間、投影三角形による床支持、設備・小物支持、
Near/Compact/Far、原寸自然成長、有料直接配置と拒否、保存seed、保存復元、回転、地形、建設段階、非同期生成を検査する。
旧形状に依存する既存fixtureはrevision 1へ明示的に解決し、厳密な旧assertを維持する。

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_medium_office_review -j2
build/web-ui-release/bin/metroplex_medium_office_review assets_source out/visual-reviews/medium-offices
python3 scripts/review_medium_offices.py --reuse-exports --comparison --palettes --samples 32
python3 scripts/review_medium_offices.py --reuse-exports --comparison --before --samples 32 --views front three-quarter rear
python3 scripts/review_medium_offices.py --archive-only --archive docs/visual-reviews/medium-offices-2026-10-11
ctest --test-dir build/web-ui-release --output-on-failure -j4
```

Linux Blender/Cycles CPU画像はWindows/DX12本番の証拠とは別に扱う。
都市全体のGPU性能、Windowsのガラス・影・看板・LOD遷移、既存の大量頂点破損、masterの合格は未検証。
クラウドからevaluate系bat、tools/visual_review/check.bat、ユーザーのローカルGemini APIを実行しない。

## 検査の範囲と基準比較

同じGCC 14.2 / Linux / `web-ui-release` 条件で基準コミットを別worktreeからビルドした。
建物テクスチャのLFS実体を取得し、その他カテゴリの未取得LFSとmetric-only fontの条件を揃えた。
基準は185件中168成功・16失敗・1未実行。初回変更後の186件中165成功・20失敗・1未実行から、
新規4失敗を旧モデルfixtureの前提として切り分けた。旧lobby名、full-towerの一体箱、共通素材4m周期は
revision 1へ解決し、厳密なassertと閾値を維持した。現行中密度の自然選択には原寸敷地16×18mを使う。
新revisionは専用production検査で別に検証し、基準失敗を成功に見せる目的のassert削除は行っていない。

専用検査では全3配色を同じworldとcatalogで順番に保存・復元し、Near/Compact/Farの意味別外壁の実頂点色を
解決済み配色から作った期待値と照合する。最初のseedへ戻るcache再利用も含む。
旧9revisionはcatalogのcopy/move、代入、空catalog append、再reset後もhashが一致する。
階段は26の72段と52の60段・踊場・接続を実三角形で検査し、欠損床と頭上障害の負例を検出した。
共有プロップは実AsyncParcelDressing worker、同期tile、独立した直接contextで全頂点・UV・材質・indexを比較し、
Near/Compactの全駐輪・鉢の生成、本体解除時の消去、再登録時の復帰を確認する。
70/71の庇柱は足元と柱頭の支持面を実三角形9点・許容1mmで検査し、4cm短い柱の負例を検出。
54の水槽・架台・屋根支持と水槽上面を全LODで検査し、Farの水槽欠落の負例も検出する。
26の屋根・接続床・最上踊場は相対extentsで同高・隙間なし・面重複なしを検査。
A全棟は笠木の全組を比較し、同高での平面重複を拒否する。双方に重複を作る負例を追加した。
27のテラス床・壁・側方パラペットは配列とY軸90度回転を展開した相対extentsで検査し、幅拡大による重複の負例も検出する。
自然成長の検査は明示候補parcelを使ったproduction binding・原寸fitであり、都市全体で9棟の出現頻度を観測したものではない。

全カタログ91 IDの基準145保存revisionについて、文書hashとNearメッシュの各頂点属性・indexのhashが一致した。
変更後154revisionとの差分は対象9棟のrevision 2追加だけで、欠落・変更は0。
低密度22/23/24/57はrevision 1・2とも一致する。
[照合結果](visual-reviews/medium-offices-2026-10-11/catalog-comparison.json)と
[再現用コード](visual-reviews/medium-offices-2026-10-11/catalog_hash.cpp)を保存した。
集約reviewが副作用として書き出す対象外住宅archive13ファイルは、試験前の内容へ正確に復元する。

## 実画像で見つけた問題と修正

初回はproductionの本体＋建築外構を出力し、低サンプルCPU画像で形状を確認した（共有小物は初回未添付）。
初回9棟斜め画像を `first-pass-office-*-three-quarter.jpg` として残した。
最終撮影はproduction配置後の本体・完成敷地・Near/Compactの共有小物を対象にする。
配色比較だけは本体＋建築外構で、共有小物は付けない。旧revision比較は保存された旧敷地で撮影する。

- A群: 中間床と外壁の同面による黒線を床板の内側への納まりで解消。26の交互階段と屋根への到達を作り直した。
  再撮影でパラペット下の5cmの浮きと窓に重なる盤・案内板を検出し、壁への重なり、窓間ピア、基礎付き独立案内板へ修正。
  俯瞰で26の屋根接続床と踊場の同面重複、全3棟の笠木隅の4cm重複も検出し、隙間のない突合せへ修正。
  27のテラスには側方笠木を追加し、前方笠木・上階壁との接合まで整えた。
  テラス床と下階壁の同面重複も床の内側への納まりで解消し、側方パラペットを前方へ突合せた。
- B群: 42の過剰な汚れ反復を抑え、51/52の側面窓を3分割へ。透明フラグの意味名を正し、52の設備と立上りの交差を解消。
  外階段の頭上を塞ぐ全幅斜板を左右の側桁へ変更し、踊場を各階の実開口・閉じた戸へ接続した。
- C群: 透明材の意味名を修正し、案内・郵便箱・電気盤の壁支持を確保。屋根支持高さとパラペット角を接続し、71角の同面黒線を解消。
  最終LODレビューで54の大きな受水槽がFarだけ消えることを発見し、槽と架台をFarにも保持。
  70の庇柱の上端が4cm届いていなかったため、柱下端を維持して庇下面まで伸ばした。54Farと70の全19画像を再撮影し、実画素で修正を確認した。

CPUレンダラーは実UV・実テクスチャと材質値を使うが、native shaderを完全再現しない。
夜は発光値を暖色の定常発光へ近似し、nativeの部屋別点灯・時刻マスク・DX12反射は再現しない。
看板のUVは実メッシュのままで、画像側で向きや文字を修正していない。
外観が見える範囲を超えて室内を制作済みと扱わない。Aは不透明な窓テクスチャとblind valance、
B/Cは透明窓・床・天井、Cの一部玄関は受付形状まで。家具付き全階室内や館内移動経路は未実装。

## 単体予算

本体＋建築外構の頂点数。共有小物・地形支持の追加分や都市全体のGPUコストを表す数値ではない。
NearはCompact本体とDetailの合計であり、Farにも敷地・主開口・外階段を残す。

|ID|編集object数|Near|Compact|Detail|Far|
|---:|---:|---:|---:|---:|---:|
|25|321|15000|8260|6740|11736|
|26|419|15744|8984|6760|13104|
|27|227|10440|5800|4640|8184|
|42|260|15384|10104|5280|13392|
|51|166|8640|5640|3000|7512|
|52|319|15456|9636|5820|13344|
|54|186|14064|8784|5280|11880|
|70|209|10368|6368|4000|8472|
|71|244|16944|10804|6140|14616|

全棟で編集object上限512、単体Near 50,000、Far 18,000頂点以内。
Near/Far予算は今回の単体検査用上限であり、都市GPU性能の合格を意味しない。

## 最終テスト結果

最終の形状・検査修正後、`web-ui-release` の全targetビルドを `-k0` で実行。
Linuxで既存のWindows専用 `metroplex` と `render_benchmark` が `Windows.h` 不在で失敗し、その他の生成可能targetは成功した。
4件の修正fixtureと中・低密度reviewの関連6試験は全成功。その後の集約は **186件中169成功・既存16失敗・1未実行**。
基準と同名の16失敗・1未実行で、**新規失敗0**。
[基準](visual-reviews/medium-offices-2026-10-11/baseline-summary.json)、
[最終](visual-reviews/medium-offices-2026-10-11/final-summary.json)、
[差分](visual-reviews/medium-offices-2026-10-11/test-comparison.json)、
[最終ログ](visual-reviews/medium-offices-2026-10-11/final-ctest.log)を保存した。
試験所要時間はCPU画像生成との並行実行で変動し、性能比較には使っていない。

既存失敗は駅設備・文字・支持関連、未取得asset/UI payload、building detail/parcel worker、
工業旧archive固定hashなどを含み、今回範囲外として残した。1未実行はWindowsゲーム実行形式を要する検証。
失敗理由の詳細は[基準一覧](visual-reviews/medium-offices-2026-10-11/baseline-failures.json)と
[最終一覧](visual-reviews/medium-offices-2026-10-11/final-failures.json)を参照。
全targetビルドや全集約の終了codeを成功と表記しない。

## 最終画像・納品記録

[9棟の一覧](visual-reviews/medium-offices-2026-10-11/medium-offices-overview.jpg)と
[画像検証記録](visual-reviews/medium-offices-2026-10-11/CPU_REVIEW.md)を保存した。
最終形状の現行171枚（各棟19枚）を実画素で確認し、旧版27枚と合わせて198枚を保存した。
入力mesh SHA256、昼夜7方向の同一カメラ、旧/新3方向の同一カメラをarchive時に照合した。
画像レビューで検出した修正必須の問題は修正・再撮影後に再確認済み。
最終ソースと試験の対応は `final-source-sha256.json`、撮影との対応は `archive-manifest.json` に記録した。

一覧画像は新しいLibrary成果物へ保存した。
`library_file_id=libfile_6891cb8509888191b796f79d8e6da809`、`current_version_number=0`。
作成APIの成功応答、Libraryのread/list、ローカルへ適用した版xattrを確認。
Libraryのread/listでは `version_id=null` のため、版番号は作成応答の0をそのまま記録する。
[保存結果](visual-reviews/medium-offices-2026-10-11/library-delivery.json)に転送方法・サイズ・元画像SHA256を残した。
