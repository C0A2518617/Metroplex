import { describe, expect, it } from "vitest";
import { readFileSync, readdirSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { assertCommandPayload, UI_COMMAND_FIELDS } from "./commandSchema";
import { sendCommand } from "./webViewBridge";

describe("React command wire schema", () => {
  it("keeps every advertised field within the native allowlist", () => {
    const native=readFileSync(new URL("../../../../engine/ui/web_message_contract.cpp",import.meta.url),"utf8");
    const allowlist=native.slice(native.indexOf("std::string_view allowed_keys("),native.indexOf("bool key_allowed("));
    const allowed=new Map<string,Set<string>>();
    for (const match of allowlist.matchAll(/if\s*\(([\s\S]*?)\)\s*return\s*"([^"]*)";/g))
      for (const type of match[1].matchAll(/type\s*==\s*"([^"]+)"/g))
        allowed.set(type[1],new Set(match[2].split(" ")));
    for (const [type,fields] of Object.entries(UI_COMMAND_FIELDS)) {
      expect(allowed.has(type),type).toBe(true);
      for (const key of Object.keys(fields)) {
        expect(allowed.get(type)?.has(key),`${type}.${key}`).toBe(true);
      }
    }
  });

  it("covers literal command names used by current React callers", () => {
    const root=fileURLToPath(new URL("../",import.meta.url));
    for (const relative of readdirSync(root,{recursive:true})) {
      const name=String(relative);
      if (!/\.tsx?$/.test(name) || /\.test\./.test(name)) continue;
      const source=readFileSync(`${root}/${name}`,"utf8");
      for (const match of source.matchAll(/sendCommand\(\s*"([^"]+)"/g))
        expect(Object.hasOwn(UI_COMMAND_FIELDS,match[1]),`${name}: ${match[1]}`).toBe(true);
    }
  });

  it("audits literal legacy and RmlUi command names against native ingress", () => {
    const root=new URL("../../../../",import.meta.url);
    const native=readFileSync(new URL("engine/ui/web_message_contract.cpp",root),"utf8");
    const allowlist=native.slice(native.indexOf("std::string_view allowed_keys("),native.indexOf("bool key_allowed("));
    const allowed=new Set(Array.from(allowlist.matchAll(/type\s*==\s*"([^"]+)"/g),match=>match[1]));
    const rml=readFileSync(new URL("engine/ui/rml_construction.cpp",root),"utf8");
    const rmlTypes=Array.from(rml.matchAll(/\\"type\\":\\"([^\\]+)\\"/g),match=>match[1]);
    expect(rmlTypes.length).toBeGreaterThan(0);
    for (const type of rmlTypes) expect(allowed.has(type),`RmlUi ${type}`).toBe(true);
    const paths=["workplace/runtime.js",...readdirSync(new URL("workplace/legacy/",root))
      .filter(name=>name.endsWith(".js")).map(name=>`workplace/legacy/${name}`)];
    for (const path of paths) {
      const source=readFileSync(new URL(path,root),"utf8");
      for (const match of source.matchAll(/\btype\s*:\s*['"]([^'"]+)['"]/g)) {
        // Internal land-use descriptors and the local V2 frame accumulator
        // are not posted commands. The latter emits Begin/Surface/Commit.
        if (path==="workplace/legacy/app.js" && ["residential","commercial","industrial","office"].includes(match[1])) continue;
        if (path==="workplace/legacy/material-theme.js" && match[1]==="nativeGlassSurfaces") continue;
        expect(allowed.has(match[1]),`${path}: ${match[1]}`).toBe(true);
      }
    }
  });

  it("accepts flat typed payloads and partial native configuration edits", () => {
    expect(()=>assertCommandPayload("ready",{})).not.toThrow();
    expect(()=>assertCommandPayload("hudReady",{})).not.toThrow();
    expect(()=>assertCommandPayload("roadHeightMode",{mode:"FollowTerrain"})).not.toThrow();
    expect(()=>assertCommandPayload("infoOverlayOpacity",{value:.75,commit:false})).not.toThrow();
    expect(()=>assertCommandPayload("railTrackConfig",{height:6})).not.toThrow();
    expect(()=>assertCommandPayload("railTrackConfig",{tracks:4})).not.toThrow();
    expect(()=>assertCommandPayload("municipalityBrush",{active:false})).not.toThrow();
  });

  it("accepts the route sheet railService payloads", () => {
    for (const payload of [
      { action:"setStopPlatform", serviceId:4, stopIndex:2, delta:1 },
      { action:"setStationStop", serviceId:4, stationId:9, stop:false },
      { action:"duplicateType", serviceId:4 },
      { action:"addType", serviceId:4, serviceType:"Custom" },
      { action:"setVehicle", serviceId:4, vehicleType:"mtpx_1326", cars:6 },
      { action:"setReservationFactor", serviceId:4, factor:3 },
      { action:"setFormation", serviceId:4, cars:10 },
    ]) expect(()=>assertCommandPayload("railService",payload),payload.action).not.toThrow();
    expect(()=>assertCommandPayload("railService",{ action:"setStationStop", serviceId:4, stationId:9, stop:"no" })).toThrow(TypeError);
    expect(()=>assertCommandPayload("railService",{ action:"setVehicle", serviceId:4, vehicleType:6 })).toThrow(TypeError);
  });

  it("accepts typed roadBuilder payloads including string-or-number value fields", () => {
    for (const payload of [
      { action:"openPreset", preset:"Local" },
      { action:"selectAsset", assetKey:"builtin:local:1" },
      { action:"selectElement", elementId:2 },
      { action:"setName", value:"Station Ave" },
      { action:"setWidth", value:3.5 },
      { action:"setDirection", value:"Bidirectional" },
      { action:"setSpeed", value:60 },
      { action:"moveElement", direction:-1 },
      { action:"toggleMode", mode:2 },
      { action:"setAccess", enabled:true },
      { action:"addElement", elementType:"Sidewalk" },
    ]) expect(()=>assertCommandPayload("roadBuilder",payload),payload.action).not.toThrow();
    expect(()=>assertCommandPayload("roadBuilder",{ action:"setAccess", enabled:"yes" })).toThrow(TypeError);
    expect(()=>assertCommandPayload("roadBuilder",{ action:"setWidth", value:true })).toThrow(TypeError);
  });

  it.each(["type","protocolVersion","requestId","payload"])("rejects reserved/nested envelope override %s", key => {
    expect(()=>assertCommandPayload("roadElevation",{height:6,[key]:"override"})).toThrow(TypeError);
  });

  it("rejects unknown, missing, mistyped and nonfinite values", () => {
    for (const [type,payload] of [
      ["invented",{}], ["roadElevation",{}], ["roadElevation",{height:"6"}],
      ["roadElevation",{height:NaN}], ["roadElevation",{height:Infinity}],
      ["roadElevation",{height:{value:6}}], ["roadElevation",null],
      ["hudReady",{unexpected:true}], ["infoOverlayOpacity",{value:1,commit:1}],
    ] as const) expect(()=>assertCommandPayload(type,payload)).toThrow(TypeError);
  });
});

// Checked by tsc, never executed: wrong names, fields and primitive kinds must
// fail before runtime. The native schema still checks enums and numeric bounds.
function compileTimeContracts() {
  // @ts-expect-error command names are closed
  sendCommand("unknown",{});
  // @ts-expect-error required height cannot be omitted
  sendCommand("roadElevation",{});
  // @ts-expect-error payload cannot replace the envelope
  sendCommand("roadElevation",{height:6,type:"control"});
  // @ts-expect-error number fields are not strings
  sendCommand("roadElevation",{height:"6"});
  sendCommand("railTrackConfig",{tracks:4});
  // @ts-expect-error only supported track counts may be sent
  sendCommand("railTrackConfig",{tracks:3});
  // @ts-expect-error readiness has no payload fields
  sendCommand("hudReady",{value:1});
}
void compileTimeContracts;
