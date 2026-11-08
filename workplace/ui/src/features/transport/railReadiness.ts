// Player-facing copy for native RailServiceOpeningStatus names. Used when the
// snapshot carries only `readiness` (older frames) instead of `issue`.
export const railReadinessCopy: Record<string, [string, string]> = {
  ServiceMissing: ["路線情報を更新してください。", "Refresh the service list."],
  StopsInvalid: ["有効な停車駅を2駅以上設定してください。", "Select at least two valid station stops."],
  RouteMissing: ["停車駅間を線路で接続してください。", "Connect the selected stops with track."],
  RouteEdgeMissing: ["撤去された区間を再建し、停車駅を接続してください。", "Rebuild the removed segment and reconnect the stops."],
  RouteEdgeDisabled: ["使用停止中の線路を修復または交換してください。", "Repair or replace the disabled track segment."],
  RouteDisconnected: ["線路を選択した駅ホームまで接続してください。", "Connect the route to each selected station platform."],
  RouteTooComplex: ["線形を簡略化して線路区間数を減らしてください。", "Simplify the alignment to reduce its track segments."],
  DepotMissing: ["この路線に車庫を割り当ててください。", "Assign a depot to this service."],
  DepotDisabled: ["割り当てた車庫を使用可能にしてください。", "Enable the assigned depot."],
  DepotDisconnected: ["車庫の出入口を地上線へ接続してください。", "Connect the depot throat to surface track."],
  NoTrainsets: ["編成を1本以上割り当ててください。", "Assign at least one trainset."],
  TooManyTrainsets: ["編成数を運行上限以内に減らしてください。", "Reduce trainsets to the supported limit."],
  PlatformTooShortForFormation: ["編成を短くするか、対応するホームを使用してください。", "Shorten the formation or use platforms that fit it."],
  RouteTooShortForFormation: ["編成数を減らすか、路線を延長してください。", "Reduce trainsets or lengthen the route."],
  InvalidFormation: ["編成の車両構成を見直してください。", "Review the train formation."],
};
