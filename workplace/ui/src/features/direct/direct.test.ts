import { describe, expect, it } from "vitest";
import { filterDirectBuildings } from "./index";
const items = [
  {id:"a:1", name:"Maple Detached",use:0,price:132,width:10,depth:12},
  {id:"b:2", name:"Corner Grocery",use:1,price:500,width:18,depth:14},
  {id:"c:1", name:"Metro Offices",use:4,price:1200,width:20,depth:25},
];
describe("authoritative direct building catalog", () => {
  it("filters by use and name without changing IDs or prices", () => {
    expect(filterDirectBuildings(items," maple ",-1)).toEqual([items[0]]);
    expect(filterDirectBuildings(items,"",4)).toEqual([items[2]]);
    expect(filterDirectBuildings(items,"maple",1)).toEqual([]);
    expect(filterDirectBuildings(items,"",-1)).toEqual(items);
    expect(filterDirectBuildings([],"",-1)).toEqual([]);
  });
});
