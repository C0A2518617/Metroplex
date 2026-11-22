// Structural guards for fields consumed by React. Unknown native metadata stays
// additive; absent optional sections remain compatible with legacy/mock frames.
// This validates wire shapes, not simulation values or gameplay rules.
type Guard = (value: unknown) => boolean;
const text: Guard = value => typeof value === "string";
const number: Guard = value => typeof value === "number" && Number.isFinite(value);
const boolean: Guard = value => typeof value === "boolean";
const record = (value: unknown): value is Record<string, unknown> =>
  !!value && typeof value === "object" && !Array.isArray(value);
const list = (item: Guard): Guard => value => Array.isArray(value) && value.every(item);
const nullable = (guard: Guard): Guard => value => value === null || guard(value);
const shape = (fields: Record<string, Guard>, required: readonly string[] = []): Guard => value =>
  record(value) && required.every(key => Object.hasOwn(value,key)) &&
  Object.entries(fields).every(([key,guard]) => !Object.hasOwn(value,key) || guard(value[key]));
const fields = (keys: string, guard: Guard) => Object.fromEntries(keys.split(" ").map(key => [key,guard]));
const numericList = list(number);
const metric = shape({label:text,value:text},["label","value"]);
const line = shape({
  ...fields("active canFinish hasTrack hasStations hasDepot trackReady depotReady invalid",boolean),
  ...fields("type message",text), ...fields("stopCount stationCount lengthKm",number),
  stops:list(value => text(value) || shape({
    ...fields("name label stationName",text),...fields("stationId trackIndex stopNodeId",number),
  })(value)),
});
// Route-sheet fields are optional and lenient per entry: the sheet skips a
// malformed stop point instead of rejecting the whole authoritative frame.
const stopPoint = shape({
  ...fields("stationId trackIndex trackCount",number),stationName:text,stop:boolean,
});
const service = shape({
  ...fields("id lineId riders fare frequency headwayMinutes trainsets mtpxCars load operatingCost fareRevenue operatingBalance cars reservationFactor",number),
  ...fields("name displayName color type state readiness readinessMessage vehicleType",text),
  circular:boolean,stops:list(text),stoppingPattern:list(value => boolean(value) || number(value)),
  stopPoints:list(stopPoint),issue:nullable(shape({...fields("code ja en",text)})),
});
const railVehicle = shape({
  ...fields("vehicleType label labelEn",text),...fields("cars capacity lengthMetres",number),
});
const construction = shape({
  ...fields("anarchy active valid snapEnabled manualCurve roadSnapEnabled roadSnapNode roadSnapSegment roadSnapGuideline roadSnapOrthogonal roadSnapLength roadSnapGrid roadParallel positionSnapEnabled angleSnapEnabled snapped",boolean),
  ...fields("reason roadMode roadPhase kind phase",text),
  ...fields("cost gridSpacing gridRoads gridWidth gridDepth gridWidthLines gridDepthLines distance grade",number),
});
const catalogItem=shape({
  ...fields("id feature category price upkeep capacity footprint condition",text),available:boolean,
},["id"]);
const feedItem=shape({
  ...fields("id title titleJa summary summaryJa category tier time cause action sourceKey",text),
  ...fields("tone publishedTick",number),archived:boolean,
  facts:value => record(value) && Object.values(value).every(number),
  metrics:list(metric),evidence:list(text),
},["id"]);
const selectedTrain=shape({
  ...fields("selectionToken lineName vehicleName serviceType",text),
  ...fields("serviceId trainsetIndex speedKmh",number),
  ...fields("dwelling signalHeld canDelete canCabView cabViewActive",boolean),
  stops:list(shape({stationId:number,name:text,
    status:value => ["past","current","next","future"].includes(String(value)) && text(value),
    etaSeconds:nullable(number),
  },["stationId","name","status","etaSeconds"])),
},["selectionToken","lineName","vehicleName","serviceType","serviceId","trainsetIndex","speedKmh",
  "dwelling","signalHeld","canDelete","canCabView","cabViewActive","stops"]);

const snapshotFields = shape({
  ...fields("snapshotRevision snapshotBaseRevision cityFeedSession population cash revenue expenses year month hour minute speed monthProgress constructionCostMultiplier maintenanceCostMultiplier roadElevation infoOverlayOpacity",number),
  ...fields("uiScreen dayPhase cityName difficulty roadHeightMode activeDataView",text),
  ...fields("snapshotDelta cityActive dataPanelOpen roadDistribution",boolean),
  snapshotRetainedFields:list(text),
  capabilities:value => record(value) && Object.values(value).every(boolean),
  constructionCatalog:shape({revision:number,items:list(catalogItem)},["items"]),
  directConstruction:shape({selectedId:text,items:list(shape({
    ...fields("id name thumbnail",text),...fields("use price width depth",number),
  },["id","name","use","price","width","depth"]))},["selectedId","items"]),
  cityFeed:list(feedItem),
  history:shape({dates:list(text),...fields("population populationBirths populationDeaths populationInflow populationOutflow populationNetChange",numericList)}),
  demand:shape({values:numericList}),demoClock:shape({active:boolean,remainingSeconds:number}),
  selectedTrain:nullable(selectedTrain),construction,railVehicleCatalog:list(railVehicle),
  rail:shape({
    ...fields("snapEnabled manualCurve smoothGrade",boolean),...fields("trackCount heightOffset platformCars",number),
    elevationMode:text,line,services:list(service),construction,
    impact:shape({...fields("candidateTripsPerHour servedTripsPerHour unservedTripsPerHour modeShare roadMaxVolumeCapacity jobAccessibility",number),transportFeedbackAvailable:boolean}),
  }),
  terrain:shape({
    ...fields("active canUndo canRedo underground canInfrastructureUndo canInfrastructureRedo",boolean),
    ...fields("mode falloff",text),...fields("radius strength cut fill affected",number),
  }),
  areaTool:shape({ ...fields("active snapEnabled snapped",boolean),
    ...fields("mode status",text), ...fields("points count cost",number) }),
  zoning:shape({
    ...fields("autoPreset category paintMode",text),...fields("roadside active erasing",boolean),
    ...fields("density depth",number),
  }),
  unlocks:shape({...fields("collector arterial industrial civic rail highway rapidRail",boolean),industrialReason:text}),
  waste:shape({...fields("generated capacity serviceRatio",number)}),
  roadBuilder:shape({assets:list(shape({...fields("key name",text),...fields("revision width",number)},["key","name"]))}),
  regionalNetwork:shape({status:text,
    municipalities:list(shape({...fields("id population cells areaKm2",number),name:text,isDefault:boolean,
      color:value => Array.isArray(value) && value.length===3 && value.every(number),
      label:shape({x:number,y:number,z:number}),
    },["id","name"])),
    paint:shape({...fields("active erase canUndo",boolean),...fields("radius target cellSize revision",number)}),
  }),
  regionalTransport:shape({
    ...fields("tool selected journeys arrivals",number),status:text,pendingStops:numericList,
    costs:shape({...fields("busStop harbor airfield cargoPort regionalAirport",number)}),
    connections:list(shape({...fields("id kind x z",number),name:text,connected:boolean},["id","kind","name","x","z","connected"])),
    facilities:list(shape({...fields("id kind x z passengersPerHour monthlyRevenue monthlyCost",number),name:text,connected:boolean},["id","kind","name","x","z","connected"])),
    lines:list(shape({...fields("id buses passengers passengersPerHour monthlyRevenue monthlyCost",number),name:text,enabled:boolean,connected:boolean,stops:numericList},["id","name","buses","passengers","enabled","connected","stops"])),
  },["tool","selected","journeys","arrivals","status","pendingStops","connections","facilities","lines"]),
  development:shape({
    ...fields("zoneCells frontageCells formedParcels parcels buildings underConstruction population developmentThreshold powerService waterService sewageService",number),
    pressureByUse:numericList,vacancyByUse:numericList,rejectionsByUse:list(numericList),
  }),
  upgrade:shape({...fields("active valid",boolean),...fields("kind reason",text),...fields("cost distance",number)}),
  inspection:shape({visible:boolean,id:number,...fields("kind title subtitle displayName address infoView",text),
    rows:list(shape({label:text,value:text})),advancedRows:list(shape({label:text,value:text})),
    reasons:list(shape({...fields("problem cause action severity",text)})),
  }),
  // These sections are consumed by legacy panels too; reject malformed list
  // containers without requiring fields omitted by older transition fixtures.
  stationExtension:shape({
    ...fields("available canExtend active valid anarchy",boolean),
    ...fields("id currentLength currentCars cars targetLength cost previewRevision",number),
    ...fields("reason reasonCode topologyCode",text),overlapWarning:value => text(value) || boolean(value),
    presets:list(shape({cars:number,length:number},["cars","length"])),affectedServices:list(service),
  }),
  stationModules:shape({
    ...fields("available active valid anarchy canRemove",boolean),
    ...fields("id kind slotId moduleId cost previewRevision",number),
    ...fields("operation reason reasonCode overlapWarning",text),
    slots:list(shape({...fields("id kind moduleId cost",number),occupied:boolean},["id","kind","occupied"])),
    installed:list(shape({...fields("id kind slotId",number)},["id","kind","slotId"])),
  }),
});

export function hasSafeSnapshotFields(value: unknown): boolean { return snapshotFields(value); }
