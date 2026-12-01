import { describe, expect, it } from "vitest";

import { relinkSummary } from "./relink";

describe("relinkSummary", () => {
  it("counts relinked links and names the folder", () => {
    expect(relinkSummary({ count: 21, locators: 21, missing: [], searched: 40, truncated: false }, "/Volumes/Media/Audio Files")).toBe("Relinked 21 of 21 media links to files in Audio Files.");
  });

  it("lists up to five missing files and says when the search stopped", () => {
    const missing = ["a.wav", "b.wav", "c.wav", "d.wav", "e.wav", "f.wav", "g.wav"];
    expect(relinkSummary({ count: 3, locators: 10, missing, searched: 200000, truncated: true }, "C:\\Media\\").split("\n")).toEqual([
      "Relinked 3 of 10 media links to files in Media.",
      "Not found: a.wav, b.wav, c.wav, d.wav, e.wav and 2 more.",
      "Only the first 200,000 files in the folder were searched.",
    ]);
  });
});
