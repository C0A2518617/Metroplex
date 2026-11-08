import { describe, expect, it } from "vitest";
import { isPlayerSnapshot } from "./protocol";

describe("player UI protocol", () => {
  it("accepts the versioned snapshot and the legacy transition shape", () => {
    expect(isPlayerSnapshot({ type:"snapshot", protocolVersion:1 })).toBe(true);
    expect(isPlayerSnapshot({ type:"snapshot" })).toBe(true);
  });

  it("rejects unrelated and invalid messages", () => {
    expect(isPlayerSnapshot({ type:"event" })).toBe(false);
    expect(isPlayerSnapshot({ type:"snapshot", protocolVersion:"1" })).toBe(false);
    for (const version of [0,-1,1.5,2,NaN,Infinity,null])
      expect(isPlayerSnapshot({type:"snapshot",protocolVersion:version})).toBe(false);
    expect(isPlayerSnapshot([])).toBe(false);
  });

  it("accepts representative native sections and the minimal startup frame", () => {
    expect(isPlayerSnapshot({type:"snapshot",protocolVersion:1,uiScreen:"City",cityActive:true,population:100000})).toBe(true);
    expect(isPlayerSnapshot({type:"snapshot",protocolVersion:1,
      constructionCatalog:{revision:1,items:[{id:"road.local",feature:"roads",category:"local",available:true,price:"300万円 / m"}]},
      directConstruction:{selectedId:"house",items:[{id:"house",name:"House",use:0,price:100,width:8,depth:10}]},
      selectedTrain:{selectionToken:"train-1",serviceId:1,trainsetIndex:0,lineName:"Local",vehicleName:"Commuter",
        serviceType:"Local",speedKmh:24,dwelling:false,signalHeld:false,canDelete:true,canCabView:true,cabViewActive:false,
        stops:[{stationId:1,name:"Central",status:"next",etaSeconds:null}]},
      stationExtension:{available:false,overlapWarning:"",presets:[{cars:3,length:65}],affectedServices:[]},
      stationModules:{available:false,overlapWarning:"",slots:[],installed:[]},
      rail:{line:{stops:["Central",{name:"West",stationId:2}]},services:[]},
      regionalNetwork:{municipalities:[{id:1,name:"Metroplex",isDefault:true,color:[1,.5,0]}]},
      cityFeed:[{id:"news-1",title:"A story",facts:{population:100},metrics:[{label:"Population",value:"100"}],evidence:["Measured"]}],
      history:{dates:["1950/01"],population:[100],populationBirths:[-1]},demand:{values:[.2,.4,.3,.1]},
      unknownNativeMetadata:{capacityRatio:null},
    })).toBe(true);
    expect(isPlayerSnapshot({type:"snapshot",selectedTrain:null,stationExtension:{overlapWarning:true}})).toBe(true);
  });

  it("rejects malformed collections and primitive fields React dereferences", () => {
    for (const body of [
      {cityName:{}},{population:NaN},{cityActive:"true"},{cityFeed:{}},{cityFeed:[null]},
      {cityFeed:[{id:"news-1",metrics:[{label:"Jobs",value:{}}]}]},
      {constructionCatalog:{items:{}}},{constructionCatalog:{items:[null]}},
      {directConstruction:{selectedId:"a",items:[{id:"a",name:7}]}},
      {rail:{services:{}}},{rail:{line:{stops:[null]}}},
      {regionalNetwork:{municipalities:[null]}},{roadBuilder:{assets:[{key:"a",name:"A",width:"wide"}]}},
      {history:{population:{length:1}}},{history:{dates:[{}]}},{demand:{values:[Infinity]}},
      {selectedTrain:{}},{stationModules:{slots:"bad"}},
    ]) expect(isPlayerSnapshot({type:"snapshot",protocolVersion:1,...body}),JSON.stringify(body)).toBe(false);
  });

  it("accepts route-sheet service fields and the rail vehicle catalog", () => {
    const service = { id:3, lineId:3, name:"中央線", type:"Local", circular:true, vehicleType:"mtpx_1326", cars:10,
      reservationFactor:2, issue:null, stops:["東京","高尾"], stoppingPattern:[true,false],
      stopPoints:[{ stationId:1, stationName:"東京", trackIndex:0, trackCount:4, stop:true }] };
    expect(isPlayerSnapshot({ type:"snapshot", rail:{ services:[service] },
      railVehicleCatalog:[{ vehicleType:"mtpx_1326", cars:10, label:"MTPX1326-10", labelEn:"MTPX1326-10", capacity:800, lengthMetres:202 }],
    })).toBe(true);
    expect(isPlayerSnapshot({ type:"snapshot", rail:{ services:[{ ...service,
      issue:{ code:"DepotMissing", ja:"車庫がありません", en:"No depot" } }] } })).toBe(true);
    // Older frames without the new fields stay valid.
    expect(isPlayerSnapshot({ type:"snapshot", rail:{ services:[{ id:3, stops:["東京"], stoppingPattern:[true] }] } })).toBe(true);
    for (const body of [
      { rail:{ services:[{ ...service, stopPoints:{} }] } },
      { rail:{ services:[{ ...service, stopPoints:[{ stationId:"1" }] }] } },
      { rail:{ services:[{ ...service, circular:"yes" }] } },
      { rail:{ services:[{ ...service, issue:"DepotMissing" }] } },
      { railVehicleCatalog:{} }, { railVehicleCatalog:[{ vehicleType:"mtpx_1326", cars:"10" }] },
    ]) expect(isPlayerSnapshot({ type:"snapshot", ...body }), JSON.stringify(body)).toBe(false);
  });

  it("requires complete numeric direct-building rows before rendering prices", () => {
    const item={id:"house",name:"House",use:0,price:100,width:8,depth:10};
    for (const field of ["use","price","width","depth"] as const) {
      const incomplete:Record<string,unknown>={...item};
      delete incomplete[field];
      expect(isPlayerSnapshot({type:"snapshot",directConstruction:{selectedId:"house",items:[incomplete]}}),field).toBe(false);
    }
  });
});
