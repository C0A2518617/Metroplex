import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it, vi } from "vitest";

describe("retained transport management navigation", () => {
  it("opens the requested management tab without clicking a native toolbar control", () => {
    const listeners: Array<(event:{data:unknown})=>void> = [];
    const openTransport=vi.fn();
    const postMessage=vi.fn();
    const querySelector=vi.fn(()=>null);
    const document={
      body:{classList:{toggle:vi.fn()},dataset:{}},head:{appendChild:vi.fn()},
      createElement:()=>({textContent:""}),querySelector,querySelectorAll:()=>[],
      getElementById:()=>null,addEventListener:vi.fn(),
    };
    const window={
      MetroplexUI:{openTransport},addEventListener:vi.fn(),
      chrome:{webview:{postMessage,addEventListener:(_name:string,callback:(event:{data:unknown})=>void)=>listeners.push(callback)}},
    };
    class Observer { observe() {} }
    const source=readFileSync(new URL("../../../legacy/rml-construction.js",import.meta.url),"utf8");
    runInNewContext(source,{window,document,MutationObserver:Observer,ResizeObserver:Observer,requestAnimationFrame:()=>1});
    querySelector.mockClear();

    for(const action of ["transportBus","transportExternal","transportService"])
      listeners[0]({data:{type:"retainedConstruction",action}});

    expect(openTransport.mock.calls.map(call=>call[0])).toEqual(["bus","external","service"]);
    expect(querySelector).not.toHaveBeenCalled();
    expect(postMessage).not.toHaveBeenCalled();
  });
});
