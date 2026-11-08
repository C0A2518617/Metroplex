import { sendCommand } from "../../bridge/webViewBridge";
import { MAX_RESERVATION_FACTOR, MIN_RESERVATION_FACTOR, yenToFare } from "./routeSheetModel";

// Every route sheet edit is one flat railService command. The engine validates
// ranges, routing and depot limits and answers through the next snapshot.

// Absolute values (the reservation factor) can be stepped faster than a
// snapshot returns. Remember the last value sent for a short while so quick
// wheel steps accumulate instead of resending the same number.
const pendingFactor = new Map<number, { value: number; at: number }>();
const PENDING_MS = 1500;

export function resetRouteSheetPending(): void {
  pendingFactor.clear();
}

export const routeSheetCommands = {
  renameType(serviceId: number, name: string) {
    sendCommand("railService", { action:"renameType", serviceId, name });
  },
  renameLine(serviceId: number, name: string) {
    sendCommand("railService", { action:"renameLine", serviceId, name });
  },
  setFareYen(serviceId: number, yen: number) {
    sendCommand("railService", { action:"setFare", serviceId, fare:yenToFare(yen) });
  },
  stepTrainsets(serviceId: number, delta: 1 | -1) {
    sendCommand("railService", { action:delta > 0 ? "trainsetsUp" : "trainsetsDown", serviceId });
  },
  setVehicle(serviceId: number, vehicleType: string, cars: number) {
    sendCommand("railService", { action:"setVehicle", serviceId, vehicleType, cars });
  },
  stepReservationFactor(serviceId: number, current: number, delta: 1 | -1, now = Date.now()) {
    const pending = pendingFactor.get(serviceId);
    const base = pending && now - pending.at < PENDING_MS ? pending.value : current;
    const factor = Math.min(MAX_RESERVATION_FACTOR, Math.max(MIN_RESERVATION_FACTOR, Math.round(base) + delta));
    if (factor === Math.round(base)) return;
    pendingFactor.set(serviceId, { value:factor, at:now });
    sendCommand("railService", { action:"setReservationFactor", serviceId, factor });
  },
  cyclePlatform(serviceId: number, stopIndex: number, delta: 1 | -1 = 1) {
    sendCommand("railService", { action:"setStopPlatform", serviceId, stopIndex, delta });
  },
  setStationStop(serviceId: number, stationId: number, stop: boolean) {
    sendCommand("railService", { action:"setStationStop", serviceId, stationId, stop });
  },
  /** Older snapshots without stopPoints: the pre-sheet per-index toggle. */
  toggleStop(serviceId: number, stopIndex: number) {
    sendCommand("railService", { action:"toggleStop", serviceId, stopIndex });
  },
  addType(serviceId: number) {
    sendCommand("railService", { action:"addType", serviceId, serviceType:"Custom" });
  },
  duplicateType(serviceId: number) {
    sendCommand("railService", { action:"duplicateType", serviceId });
  },
  deleteType(serviceId: number) {
    sendCommand("railService", { action:"deleteType", serviceId });
  },
  deleteLine(serviceId: number) {
    sendCommand("railService", { action:"deleteLine", serviceId });
  },
  setRunning(serviceId: number, running: boolean) {
    sendCommand("railService", { action:running ? "start" : "suspend", serviceId });
  },
};

/** Wheel over a stepper cell: up (negative deltaY) increases. */
export function wheelDirection(deltaY: number): 1 | -1 | 0 {
  return deltaY < 0 ? 1 : deltaY > 0 ? -1 : 0;
}
