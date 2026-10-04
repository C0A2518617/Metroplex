import { authoritativeSnapshotStore, sendCommand } from "../bridge/webViewBridge";
import { createExternalStore } from "./externalStore";

export type TrainSelectionAction = "clear" | "delete" | "cabView";
export const pendingTrainActionStore = createExternalStore<{
  selectionToken: string;
  action: TrainSelectionAction;
} | null>(null);

authoritativeSnapshotStore.subscribe(() => {
  const pending = pendingTrainActionStore.getSnapshot();
  if (!pending) return;
  const snapshot = authoritativeSnapshotStore.getSnapshot();
  // Native advances the token for both successful and rejected commands. An
  // ordinary 10 Hz snapshot with the same token is not an acknowledgment.
  if (snapshot?.cityActive === false ||
      snapshot?.selectedTrain?.selectionToken !== pending.selectionToken)
    pendingTrainActionStore.set(null);
});

export function sendSelectedTrainAction(action: TrainSelectionAction, selectionToken: string): boolean {
  const snapshot = authoritativeSnapshotStore.getSnapshot();
  const train = snapshot?.selectedTrain;
  if (!train || snapshot?.cityActive === false || !selectionToken ||
      train.selectionToken !== selectionToken || pendingTrainActionStore.getSnapshot()) return false;
  if (action === "delete" && !train.canDelete) return false;
  if (action === "cabView" && (!train.canCabView || train.cabViewActive)) return false;
  // Set synchronously before sending: two clicks in one React render must not
  // issue duplicate mutations. Native validates this token again at execution.
  pendingTrainActionStore.set({ selectionToken, action });
  sendCommand("trainSelection", { action, selectionToken });
  return true;
}
