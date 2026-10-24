# 新HUD プロトタイプ

ブラウザで直接開ける単一HTMLの試作です。本体のコードとは独立していて、データはすべてモックです。

| ファイル | 内容 |
|---|---|
| `metroplex_ui_prototype.html` | v1：最初の試作。3階層建設メニュー、Advisor、ニュース、ヒートマップ、インスペクター |
| `metroplex_ui_prototype_v2.html` | v2：インスペクターの統合、ニュースとAdvisorの役割分担、本体スナップショットと同じ形のデータ層 |
| `metroplex_ui_prototype_v3.html` | v3：アイコンのみの建設メニュー、建設カスタムバー、スマートゾーニング、グラフ、需要メーター、財政パネル、鉄道の運行管理、元に戻す、UI scale |
| `data_map.md` | 各表示と本体のデータ・コマンドの対応表 |

URLの末尾に `#s1`〜`#s10` を付けると検証シナリオを直接開けます（v3）。F3 の開発用表示から、シナリオの切り替え、UI scale、データ出典の色分け（緑＝本体、桃＝モック）を使えます。

画像素材は `assets_source/characters/*/renders/*-avatar.png` と `workplace/title-background.png` を縮小して埋め込んでいます。
