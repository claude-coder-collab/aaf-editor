import type { MobSummary } from "./rpc";

/// The composition whose timeline tab is always open: the first top-level composition, else the first composition.
export function mainComposition(mobs: MobSummary[]): number | null {
  return (mobs.find((m) => m.kind === "composition" && m.topLevel) ?? mobs.find((m) => m.kind === "composition"))?.id ?? null;
}

/// The open timeline tabs after the mobs changed: tabs of mobs that no longer exist are dropped, and the main
/// composition's tab is kept first.
export function keepTabs(open: number[], mobs: MobSummary[], main: number | null): number[] {
  const existing = open.filter((t) => t !== main && mobs.some((m) => m.id === t));
  return main === null ? existing : [main, ...existing];
}
