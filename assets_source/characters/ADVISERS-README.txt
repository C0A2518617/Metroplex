Metroplex — 都市フィードの部門担当者

一覧: preview.html
各フォルダの preview.html で4状態、動作停止、正面・側面・背面・全身を確認。
各 .blend は骨格・表情・テクスチャを含み、MPFBなしで開いて編集可能。
新規制作6体と既存2体、計8部門。

まちづくり: 森 蓮       civic_planner/ren-mori.blend
医療: 橘 葵 医師        medical_adviser/aoi-tachibana.blend
消防: 黒田 大地         fire_adviser/daichi-kuroda.blend
警察: 佐伯 玲奈         police_adviser/reina-saeki.blend
設備: 新井 匠           utilities_adviser/takumi-arai.blend
交通: 早川 直人         transport_adviser/naoto-hayakawa.blend
教育: 藤本 結衣         education_adviser/yui-fujimoto.blend
経済・財政: 桐生 正人   finance_adviser/masato-kiryu.blend

各状態 calm / concern / urgent / pleased は96フレーム、24fps、4秒。
384×384透過PNG/WebPを workplace/portraits/<人物ID>/ に配布。
都市フィードでは実時間3D描画の代わりに、Blenderで描画した透過画像を使用。
表示中の1人だけを動かし、非表示や「動きを減らす」設定では静止画を使用。
制作素材とライセンス、再生成手順は各フォルダを参照。

一覧プレビューを起動（Metroplexルートから）:
python3 -m http.server 8771 --bind 127.0.0.1 --directory assets_source/characters
http://127.0.0.1:8771/preview.html

UIを更新して検証:
python3 -B scripts/dev_check.py build
（Metroplex必須の web-ui-release を使用）
python3 assets_source/characters/verify_delivery.py
node assets_source/characters/verify_preview.cjs
node scripts/verify_hud_refresh.cjs
ブラウザー検証にはPlaywright、画像検証にはPillowを使用。
