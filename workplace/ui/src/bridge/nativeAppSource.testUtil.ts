import { readFileSync } from "node:fs";
import { resolve } from "node:path";

// main.cpp is split into textual parts; contract tests read it as one source.
export function readNativeAppSource(repositoryRoot: string, file = "engine/app/main.cpp"): string {
  const text = readFileSync(resolve(repositoryRoot, file), "utf8");
  return text.replace(/^#include "(engine\/app\/main_parts\/\w+\.inc)"$/gm, (_, part: string) =>
    readNativeAppSource(repositoryRoot, part).replace(/\n$/, ""));
}
