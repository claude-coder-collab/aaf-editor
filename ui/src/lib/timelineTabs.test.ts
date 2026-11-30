import { describe, expect, it } from "vitest";

import type { MobSummary } from "./rpc";
import { keepTabs, mainComposition } from "./timelineTabs";

const mob = (id: number, kind: string, topLevel = false) => ({ id, kind, topLevel, name: `m${id}` }) as unknown as MobSummary;

describe("mainComposition", () => {
  it("prefers the first top-level composition", () => {
    expect(mainComposition([mob(1, "master"), mob(2, "composition"), mob(3, "composition", true)])).toBe(3);
  });

  it("falls back to the first composition, or none", () => {
    expect(mainComposition([mob(1, "master"), mob(2, "composition"), mob(4, "composition")])).toBe(2);
    expect(mainComposition([mob(1, "master"), mob(2, "source")])).toBeNull();
  });
});

describe("keepTabs", () => {
  const mobs = [mob(1, "composition", true), mob(2, "composition"), mob(3, "master")];

  it("keeps the main composition first, even if it was closed", () => {
    expect(keepTabs([2, 3], mobs, 1)).toEqual([1, 2, 3]);
    expect(keepTabs([2, 1], mobs, 1)).toEqual([1, 2]);
  });

  it("drops tabs of deleted mobs", () => {
    expect(keepTabs([1, 2, 9], mobs, 1)).toEqual([1, 2]);
    expect(keepTabs([9], mobs, null)).toEqual([]);
  });
});
