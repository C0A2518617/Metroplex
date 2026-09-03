import { beforeEach, describe, expect, it } from "vitest";
import { beginDraft, clearDraft, patchDraft, uiDraftStore } from "./draftStore";

describe("UI draft ownership", () => {
  beforeEach(() => clearDraft(uiDraftStore.getSnapshot().owner ?? ""));

  it("prevents another feature from replacing an active draft", () => {
    beginDraft("asset-builder", { name:"Station" });
    patchDraft("roads", { name:"Road" });
    expect(uiDraftStore.getSnapshot().values).toEqual({ name:"Station" });
    expect(uiDraftStore.getSnapshot().dirty).toBe(false);
  });

  it("tracks owned changes independently of authoritative snapshots", () => {
    beginDraft("roads", { width:8 });
    patchDraft("roads", { width:12 });
    expect(uiDraftStore.getSnapshot()).toMatchObject({
      owner:"roads", dirty:true, values:{ width:12 },
    });
  });
});
