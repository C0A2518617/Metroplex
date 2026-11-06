import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it, vi } from "vitest";

const source = readFileSync(new URL("../../../runtime.js", import.meta.url), "utf8");
const begin = source.indexOf("// BEGIN INPUT OWNERSHIP");
const end = source.indexOf("// END INPUT OWNERSHIP", begin);

function ownership() {
  class Input {}
  class Textarea {}
  class Select {}
  const context = {
    window:{} as Record<string, unknown>, document:{ querySelector:() => null },
    HTMLInputElement:Input, HTMLTextAreaElement:Textarea, HTMLSelectElement:Select,
    Set,
  };
  runInNewContext(source.slice(begin, end), context);
  return {
    api:(context.window as { MetroplexInputOwnership: {
      isTextEntry:(target:unknown) => boolean;
      blockingModalOpen:(root:{ querySelector:(selector:string) => unknown }) => boolean;
      worldPointerAllowed:(target:unknown, frame:unknown, modal:boolean,
        pointer:boolean) => boolean;
      createWorldHoverTracker:(publish:(active:boolean) => void) => {
        update:(target:unknown, frame:unknown) => void;
      };
      handleGameSpace:(event: { key:string; type:string; keyCode:number; target:unknown;
        repeat:boolean; preventDefault:() => void }, keys:unknown, modal:boolean) => void;
      createPointerTracker:() => {
        capture:() => void; release:() => void; active:() => boolean;
      };
      createKeyTracker:(publish:(phase:string, key:number) => void) => {
        press:(key:number) => boolean; release:(key:number) => boolean;
        releaseAll:() => void; has:(key:number) => boolean;
      };
    } }).MetroplexInputOwnership,
    Input,
  };
}

describe("web/native input ownership", () => {
  it("routes Space before controls can consume it, while leaving text and modals alone", () => {
    const { api, Input } = ownership();
    const published:Array<[string, number]> = [];
    const keys = api.createKeyTracker((phase, key) => published.push([phase, key]));
    const preventDefault = vi.fn();
    const event = { key:" ", type:"keydown", keyCode:32, target:{}, repeat:false, preventDefault };

    api.handleGameSpace(event, keys, false);
    api.handleGameSpace({ ...event, repeat:true }, keys, false);
    api.handleGameSpace({ ...event, type:"keyup" }, keys, false);
    expect(published).toEqual([["down", 32], ["up", 32]]);
    expect(preventDefault).toHaveBeenCalledTimes(3);

    preventDefault.mockClear();
    api.handleGameSpace({ ...event, target:new Input() }, keys, false);
    api.handleGameSpace(event, keys, true);
    expect(preventDefault).not.toHaveBeenCalled();
    expect(published).toHaveLength(2);
  });

  it("releases a held movement key even after focus moves into a text field", () => {
    const { api, Input } = ownership();
    const published:Array<[string, number]> = [];
    const keys = api.createKeyTracker((phase, key) => published.push([phase, key]));

    expect(keys.press(87)).toBe(true);
    expect(keys.press(87)).toBe(false);
    expect(api.isTextEntry(new Input())).toBe(true);
    keys.releaseAll();

    expect(keys.has(87)).toBe(false);
    expect(keys.release(87)).toBe(false);
    expect(keys.press(87)).toBe(true);
    expect(keys.release(87)).toBe(true);
    expect(published).toEqual([
      ["down", 87], ["up", 87], ["down", 87], ["up", 87],
    ]);
  });

  it("blocks full-screen modal layers without treating side panels as modal", () => {
    const { api } = ownership();
    const querySelector = vi.fn((_selector:string) => ({ id:"modal" }));

    expect(api.blockingModalOpen({ querySelector })).toBe(true);
    const selector = querySelector.mock.calls[0][0];
    expect(selector).toContain(".modal-layer.open");
    expect(selector).toContain(".system-layer:not([hidden])");
    expect(selector).not.toContain(".side-panel");
    expect(selector).not.toContain("#tutorialCard");
  });

  it("never forwards a UI-captured pointer to construction behind the Web UI", () => {
    const { api } = ownership();
    const frame = { id:"frame" };
    const pointer = api.createPointerTracker();

    expect(pointer.active()).toBe(false);
    expect(api.worldPointerAllowed(frame, frame, false, pointer.active())).toBe(true);
    pointer.capture();
    expect(pointer.active()).toBe(true);
    expect(api.worldPointerAllowed(frame, frame, true, false)).toBe(false);
    expect(api.worldPointerAllowed(frame, frame, false, pointer.active())).toBe(false);
    expect(api.worldPointerAllowed({ id:"button" }, frame, false, false)).toBe(false);
    pointer.release();
    expect(pointer.active()).toBe(false);
    expect(api.worldPointerAllowed(frame, frame, false, pointer.active())).toBe(true);
  });

  it("notifies native hover only when the pointer crosses the world boundary", () => {
    const { api } = ownership();
    const frame = { id:"frame" }, button = { id:"button" };
    const published:boolean[] = [];
    const hover = api.createWorldHoverTracker(active => published.push(active));
    hover.update(frame, frame);
    hover.update(button, frame);
    hover.update(button, frame);
    hover.update(frame, frame);
    expect(published).toEqual([false, true]);
  });
});
