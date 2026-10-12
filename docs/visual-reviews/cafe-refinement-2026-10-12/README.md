# 喫茶こもれび — revision 2

**LOD追補:** このページのCompact/Far画像・数値は初回実装の記録です。遠景予算の退行を修正した[最新のLOD検証](../cafe-lod-budget-2026-10-12/README.md)を参照してください。Nearの画像とhashは変更していません。

ID9 / UUID `41424c4e-47524f57-07bc025e-820e0504`。基準は `1ce7f9ffc0eb7a62376c59d34c4ea3ffc8098741`。
旧revision1のモデル・配色・保存参照は保持し、新規配置をrevision2へ更新した。

## 改善

- 5×6.5m枠内の建物を原寸で配置する。従来の高さ係数0.86を外し、最高部は3.2508mから3.78mへ。完成敷地は6.8×8.6mで、直接配置の10×12m予約と過大な空き地を解消。
- 右側の客入口は営業中に内開き。入口庇と連続した石のアプローチを追加。室内約0.98m幅、右側約0.81m幅、背面作業域について、実三角形の通行体積と床支持を検証。
- 木枠・赤茶庇・日本語看板・内装・背面設備を維持。主窓を大きな二枚に整理し、腰壁を下げ、窓庇を0.60mに深くした。椅子、テーブル、スツール、食品見本ケースの支持と高さも原寸に修正。
- Burgundy / Forest / Ochreの専用3配色。壁・屋根・庇・腰壁・座面だけを決定論的に変更し、ガラス・看板・木部・金物・照明・機器・カーテンを保護。
- 08:00–22:30は営業、22:30–23:00は片付け。片付けではカウンター作業灯だけを半出力で残す。23:00–08:00は消灯し、扉と内側のリネンカーテンを閉じる。経済・保存形式には新しい状態を追加しない。
- 踏み込み部分の磨耗と背面配管際の低い壁の湿りを、限定された不透明素材のみに薄く加えた。新規ビットマップは使わない。
- Compactの壁・開口・扉・カーテン・玄関石板は厚みと支持面を保持。Farは細かい家具や設備格子を省きつつ、屋根・看板・庇・開口・営業状態を維持。

## 同条件の比較

すべて実際の配置用production meshを使用。1280×720、同じカメラ・太陽・環境光・時刻・Cycles CPU 24 samples・同じ照明アダプタ。表示都合のトリミングはしていない。
旧調査のカメラを固定したため、原寸化後の近景では屋上機器上端が少し画面外に出る。中景では全体を確認できる。

| 条件 | revision1 | revision2 |
|---|---|---|
| 近景・昼12:00 | ![before](before-near-day.png) | ![after](after-near-day.png) |
| 近景・夜21:00 | ![before](before-near-night.png) | ![after](after-near-night.png) |
| 近景・閉店01:00 | ![before](before-near-closed.png) | ![after](after-near-closed.png) |
| 通常の中景・昼 | ![before](before-medium-day.png) | ![after](after-medium-day.png) |
| 通常の中景・夜 | ![before](before-medium-night.png) | ![after](after-medium-night.png) |
| 正面・昼 | ![before](before-front-day.png) | ![after](after-front-day.png) |
| 正面・夜 | ![before](before-front-night.png) | ![after](after-front-night.png) |

追加確認: [片付け22:45](after-front-closing.png)、[閉店正面](after-front-closed.png)、[背面設備](after-rear-day.png)、[Compact昼](after-compact-near-day.png)、[Compact夜](after-compact-night.png)、[Far昼](after-far-lod-day.png)、[Far閉店](after-far-lod-closed.png)。
通常の中景で使われるのは現行LOD閾値に従ったNear。Compact/Far画像は各実レイヤーを指定した診断であり、距離だけからLOD切替を推測したものではない。

## 検証と費用

[テスト結果](tests.log): 関連CTest **15/15成功**。カフェ、営業状態・摩耗、直接配置・配置計算、既存asset preview・製品形状・Kansa、八百屋関連を含む。
新しいカフェ検証では、自然選択と回転・地形支持、狭すぎる敷地の拒否、全LODの通行体積・床支持・原寸高さ・営業metadata、Compact+DetailのNear三角形との完全一致、保存復元・ロールバック、決定論的配色と保護対象、24棟を確認した。

[互換性](catalog-compatibility.json): 変更前の**169 revisionすべての文書hashとNearメッシュhashが一致**。比較元・比較後の全件値も同梱。

| 実行時レイヤー | rev1 頂点 / 三角形 | rev2 頂点 / 三角形 |
|---|---:|---:|
| Near | 6,868 / 3,140 | 7,324 / 3,368 |
| Compact | 3,688 / 1,550 | 4,784 / 2,098 |
| Far | 136 / 172 | 3,400 / 1,616 |

地形基礎を含み、営業状態で隠れる面も含む総量。旧Farは単純な代理形状なので、新Farは負荷が増える。新FarはNearの48%で、開閉と店の識別を維持する方を選択した。
24棟はCompact 50,352三角形、Far 38,784三角形。24棟の生成と両レイヤー構築は同梱CTest実行では約112ms（Linux CPU、画像生成と並行中。実行状況に依存）。GPUフレーム時間や街全体の性能保証ではない。

正式 `cmake --build --preset web-ui-release` は既知のLinux制約 `unknown target 'metroplex_web_ui_probe'` で停止。[実出力](official-preset.log)。同じ設定のengineと関連対象は明示targetでビルドして上記テストを実行した。
全196件の過去結果179成功・16既存失敗・1未実行を、今回の全件成功とは扱わない。今回、集計全件は再実行していない。

## 画像の限界と未検証

CyclesはWindows/DX12の画面ではない。実メッシュ、UV、実LFSテクスチャ、共有の営業スケジュールと三角形表示役割を使用する。局所照明はHLSLと同じ式を二段細分化した三角形上で計算する近似で、nativeのピクセル単位評価とは異なる。ガラス反射・間接光・影・色調・24 samplesの粒状感も異なる。局所的な手続き摩耗はCPU画像アダプタでは再現していない。

画像は中立の地面上で、実道路・歩道を含むWindows実機画面は未取得。実道路との配置操作、昼夜遷移時のDX12影キャッシュ更新、GPU性能、Windows visual acceptanceは未検証。モデル側の敷地前面・進入路・支持と自然敷地への前寄せはCPU検証で確認した。

新規ゲームLFSオブジェクトなし。既存ゲーム素材の属性を維持し、このフォルダの確認PNGだけexact-pathの通常Git例外とする。元作業と全バックアップを保護。

## 再現

`export.cpp` は配置済みカフェの実メッシュとゲームカメラを出力する。基準commitと本変更のそれぞれを独立してビルドし、基準出力先の末尾を `before`、新版を `after` とする。

```sh
# リポジトリルート、Linuxの構築済みengineを使用
c++ -std=c++20 -O2 -I . docs/visual-reviews/cafe-refinement-2026-10-12/export.cpp build/web-ui-release/lib/libmetroplex_engine.a -pthread -o /tmp/cafe-export
/tmp/cafe-export assets_source /tmp/cafe-review/after
python3 docs/visual-reviews/cafe-refinement-2026-10-12/prepare_textures.py assets_source /tmp/cafe-review/after
CAFE_REVIEW_DIR=/tmp/cafe-review/after blender -b -t 4 --python-exit-code 1 --python docs/visual-reviews/cafe-refinement-2026-10-12/render.py
ctest --test-dir build/web-ui-release -R metroplex_cafe_refinement_review --output-on-failure
```

`capture-evidence.json` に画像とメッシュのhash・カメラ・時刻・解像度を記録する。禁止されたevaluate BAT / visual_review/check.batは使用していない。
