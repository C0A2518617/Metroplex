# 220件対応：ゲーム内での見た目調整

HUDの **Inspector** ボタン、または建物の検査パネルの **描画調整** から開く。スライダーと数値入力は同じ値を操作し、画面へ反映する。「保存」で次回起動にも引き継ぎ、「リセット」で既定値へ戻す。

|目的|主な項目（保存キー）|
|---|---|
|近景の情報量と切り替わり|`detailRadius`, `detailPixelThreshold`, `detailHysteresis`, `ultraNearDetailDensity`, `nearDetailDensity`, `midDetailDensity`|
|建物周辺・屋上・道路小物|`parcel_detail_density`, `building_service_detail_density`, `road_detail_density`, `smallPropFadeDistance`|
|影の濃さ、接地、浮き|`shadowStrength`, `shadowBias`, `contactStrength`, `shadowCascadeSpread`|
|材質・汚れ|`materialRoughness`, `materialBump`, `decalStrength`, `decalFadeDistance`|
|昼・夕方・夜の色とレンズ|`exposure`, `bloomStrength`, `playDof`, `playBlur`, `playGrade`, `playFocusDepth`, `playFocusRange`|
|夜の暗部と窓の明るさ|`nightAmbient`（夜間の環境光）, `nightWindowStrength`（窓明かり）。互いに独立し、点灯率は変更しない|
|夜の用途差・遠近差|`nightResidentialDensity`, `nightCommercialDensity`, `nightIndustrialDensity`, `nightOfficeDensity`, `nightMixedDensity`, `nightNearDensity`, `nightFarDensity`|
|遠景の地形・大気・雲|`terrainMacroColor`, `terrainRelief`, `atmosphereStrength`, `atmosphereClose`～`atmosphereNational`, `cloudCoverage`, `cloudDepth`|
|植生・水面|`vegetationDetail`, `vegetationColorVariation`, `vegetationFarBlend`, `waterReflection`, `waterWaveDetail`|
|災害の演出|`disasterCameraShake`, `disasterBuildingSway`, `tsunamiWaveHeight`, `tsunamiBandWidth`, `explosionFlash`|
|電車の音量バランス|`trainMotorGain`|

建物を選択すると位置のX/Z補正と敷地表面材も変更できる。コンクリート・アスファルト・砂利・草地などを選択し、位置補正は適用ボタンで確定する。入居テナントと床面積・雇用は実際の経済状態を表示する。

GPU予算 `gpuTimeBudgetMs` の **0は自動削減なし**。正の値では実測GPU時間が継続して超過した場合に詳細、材質、影、後処理を段階的に軽くする。要求値と実効値が異なる場合はInspectorに両方表示する。予算値は性能保証ではない。GPU予算を変更した後は、落ち着いた画面で品質と時間を比較する。

屋内の細部は近景の店舗の存在感に使い、全建物の内装を常時生成しない。中景は面・簡易形状、遠景は建物の輪郭、広域は都市の集まりを優先する。見た目の好みはこの画面で調整でき、追加の承認操作を必要としない。

描画値は通常 `%LOCALAPPDATA%/Metroplex/visual_inspector.ini` に保存する。建物の位置・表面材は都市セーブへ保存する。財政・土地売買・計画・災害の発生・産業統計・BGM選択はそれぞれ専用UIを使う。
