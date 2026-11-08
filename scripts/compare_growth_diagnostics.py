"""Compare real monthly population-growth diagnostic samples, never interpolate."""
import argparse
import json
from pathlib import Path

FIELDS = ("population", "cash", "monthly_balance", "labor_force", "unemployed",
          "utility_power_ratio", "utility_water_ratio", "utility_sewage_ratio",
          "jobs_total", "traffic_max_vc", "traffic_weighted_vc", "traffic_unrouted_passengers", "waste_generated", "waste_disposed", "civic_ratios")

def samples(path):
    with Path(path).open(encoding="utf-8") as stream:
        return [x for line in stream if (x := json.loads(line)).get("event") == "sample"
                and x.get("accepted") and x.get("tick", 0) > 0 and x["tick"] % 2400 == 0]

def at_population(rows, threshold):
    row = next((x for x in rows if x.get("population", 0) >= threshold), None)
    return None if row is None else {"month": row["month"], **{k: row[k] for k in FIELDS if k in row}}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--milestones", type=int, nargs="+", default=[1000, 5000, 10000])
    args = parser.parse_args()
    base, new = samples(args.baseline), samples(args.candidate)
    result = {"baseline": str(args.baseline), "candidate": str(args.candidate),
              "milestones": {str(n): {"baseline": at_population(base, n), "candidate": at_population(new, n)}
                             for n in args.milestones}}
    print(json.dumps(result, ensure_ascii=False, indent=2, allow_nan=False))

if __name__ == "__main__":
    main()
