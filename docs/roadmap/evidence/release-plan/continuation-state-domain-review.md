# 続行状態の限定静的確認

2026-10-31整理: 以下は人口4人の試験時点の限定確認。成長の最新結果は [G01](G01.md#最新統合結果)、次の成長調査は [調査バッチ](next-growth-batch.md) を参照する。表示・実測値の契約整理と成長不成立は別課題として扱う。

strict continuation FAILを維持する。月次CSV一致は保存全体hashの差を解消しない。120か月・人口4のNOT_REACHEDは別の実成長停止で、G02の状態領域整理TODOより優先する。

太陽時刻は意図的な表示時計で、現仕様は実時間2時間で一日、倍率から独立（current-source/engine/graphics/day_night.h:43付近）。mainはwall frame_deltaで進め、solar_hourを保存・復元する。照明、時計、写真UI、店内客の営業時間と出入りへ影響する。StorefrontPedestriansは明示的に表示専用で、直接参照の範囲では家計・企業・人口・財政へ戻る経路は見つからなかった。しかしロード後の見え方は変わるため「無影響」とは言えない。

operations_msはRailNetwork::tickの実測時間で、保存と全payload hashへ入る。ダイヤ・需要・料金・現金の計算での読取りは見つからず、RailNetwork内部state_hashにも入らない。ただしstation_extension_history_signatureが読取り、mainの駅設備undo/redo拒否条件へつながる。完全に挙動から独立した値とは断定できない。

将来の仕様整理では、決定的な都市経済、保存して復元する表示位相、実測診断を明示的に分ける妥当性がある。表示時計の固定tick化や現hashからの除外は今回行わない。operations_msも保存と編集履歴guardを合わせて限定回帰で確認する必要がある。正確な参照行・hash・限界は同名JSONを参照。

共有変更、compile、追加実行、hash対象変更、閾値緩和なし。
