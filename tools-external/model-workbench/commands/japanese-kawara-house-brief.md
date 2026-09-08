# 瓦屋根の二階建て民家

- 種別: building。低密度住宅、residential / low / level 1、Japan theme。
- 敷地: 間口10 m × 奥行11 m。道路側は+Z、接地面Y=0。本体6.8 × 6.8 m、階高2.8 m。
- 時代・場所: 昭和後期〜平成の関東地方の住宅地。特定の実在住宅の複製ではない。
- 意匠: 白いモルタル外壁、濃灰色の瓦切妻屋根と棟、軒、木色の玄関、南面ベランダ、引違い窓、室外機、雨樋、小さな舗装前庭。
- 通常視距離: 約30〜80 mの俯瞰、画面上約100 pxでも屋根と玄関・ベランダが読めること。
- 制作: OpenAI Codex, 2026-09-08。japanese-detached-houseテンプレートから作成したオリジナル形状。
- テクスチャ: wall_mortar_light_01, kawara, window01_dark, concrete001, wooddeck_used, iron_plate。
- 出典: catalogs/building-textures.json と Metroplex/assets_source/textures/buildings/textures.manifest。作者OpenAI、license=project-generated。モルタルはChatGPT Image 2026-08-27、ほかはowner confirmed 2026-09-06の記録を参照。
- 予算: 最大32オブジェクト、128インスタンス、8マテリアル、20,000三角形。
- 構造: 切妻充填は3分割cylinderを回転した三角柱。屋根面はbox。基礎・舗装を含め全体を敷地内に配置。
- 検証範囲: portable検証、OBJ/HTML形状レビュー、Windows native pipeline、MetroplexのDirectX 12昼夜キャプチャ。

## 確認結果

- validate / preview / catalog: 実assets_source指定で全て成功、エラー0・警告0。
- 32 objects / 6 materials / 68 instances / 836 triangles。全体高7.54 m、最低接地Y=0。
- portable pipelineでHTML／OBJ／MTLを生成し、頂点・面・材質割当、+Z道路正面、Y=0接地、敷地内配置を構造検査。屋根・玄関・ベランダと約100px時の最終的な見え方は、同じrevisionを読むWindows製品rendererのdetail pageで確認した。
- 同梱HTMLビューアはマテリアル名由来の仮色・半透明描画で、MTLの色・画像は表示しない。実画像の存在は検証済みだが、テクスチャ倍率と最終描画はBlender/Windowsで別途確認が必要。alpha mask使用なし。
- catalogがMacのAppleDouble副ファイルをJSONとして拾ったため、今回作成分の副ファイルのみ削除して再実行し成功。
- Windows native pipeline: `apply / validate / build` がすべて成功。preview camera／thumbnailを持つ正式な編集用projectとimmutable runtime revision 6をMetroplexへ同梱した。
- DirectX 12実機キャプチャ: 1920×1050の昼・深夜detail pageを生成し、+Z側の玄関・ベランダ、Y=0接地、濃灰色の瓦面、夜間の窓点灯を確認した。
- 最終調整: 三角柱の側面をRoof、妻面をPlasterへ分け、屋根下地の明色面が瓦面を覆う問題を解消。Glassはnight scheduleが室単位で読める0.45 m反復・emission 1.0とした。
- ゲーム統合: 既存43 procedural growablesは保持し、この住宅を44番目のshipped published growableとして追加。10×11 m低密度区画から通常選択される。
- gallery受入で発見した浮遊物はモデル本体ではなく、bodyとlot dressingへ異なるheight variation seedを渡していたcapture経路の不具合。seedを統一し、切妻屋根へのgeneric rooftop equipmentも禁止した。
- 妻壁の三角柱は横向きだった初期rotationを正しい縦断面へ修正し、瓦面へ食い込むX字状の線と明色patchを除去。屋根板を薄くし、棟を八角柱化、`kawara`を0.75 m反復・明るいneutral tintへ変更して通常距離でも瓦の段差を残した。
