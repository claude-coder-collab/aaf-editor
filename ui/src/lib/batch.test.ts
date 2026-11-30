import { describe, expect, it } from "vitest";

import { fadeConversionSummary, fadeRemovalSummary, sampleAccurateEditSummary } from "./batch";

const changes = { objects: [], created: [], properties: [], referencedPropertiesChanged: false };

describe("sampleAccurateEditSummary", () => {
  it("reports nothing found", () => {
    expect(sampleAccurateEditSummary({ changes, cuts: 0, silenced: 0, mobsDeleted: 0, essenceDeleted: 0 })).toBe("No sample-accurate edits found.");
  });

  it("counts cuts, silenced frames and deleted mobs", () => {
    expect(sampleAccurateEditSummary({ changes, cuts: 10, silenced: 7, mobsDeleted: 180, essenceDeleted: 60 })).toBe(
      "Removed 17 sample-accurate edits (10 cuts, 7 silenced); deleted 180 unused mobs.",
    );
    expect(sampleAccurateEditSummary({ changes, cuts: 1, silenced: 0, mobsDeleted: 0, essenceDeleted: 0 })).toBe("Removed 1 sample-accurate edit (1 cut).");
  });

  it("reports mobs deleted when no clips were left", () => {
    expect(sampleAccurateEditSummary({ changes, cuts: 0, silenced: 0, mobsDeleted: 3, essenceDeleted: 0 })).toBe("Deleted 3 unused mobs.");
  });
});

describe("fadeConversionSummary", () => {
  const report = { changes, converted: 0, shortened: 0, cuts: 0, kept: 0, mobsDeleted: 0, essenceDeleted: 0, notes: [] as string[] };

  it("reports nothing found", () => {
    expect(fadeConversionSummary(report)).toBe("No rendered fades found.");
  });

  it("counts conversions and deleted mobs", () => {
    expect(fadeConversionSummary({ ...report, converted: 3, mobsDeleted: 27 })).toBe("Converted 3 of 3 rendered fades to audio dissolves; deleted 27 unused mobs.");
  });

  it("lists shortened, cut and kept fades, with at most five notes", () => {
    const notes = Array.from({ length: 7 }, (_, n) => `A1 at ${n}.000 s: crossfade shortened from 4 frames to 2 frames (too little media handle)`);
    const text = fadeConversionSummary({ ...report, converted: 1, shortened: 5, cuts: 1, kept: 1, notes });
    const lines = text.split("\n");
    expect(lines[0]).toBe("Converted 6 of 8 rendered fades to audio dissolves (5 shortened, 1 cut instead, 1 left rendered).");
    expect(lines.slice(1, 6)).toEqual(notes.slice(0, 5));
    expect(lines[6]).toBe("…and 2 more.");
  });
});

describe("fadeRemovalSummary", () => {
  const report = { changes, cuts: 0, silenced: 0, mobsDeleted: 0, essenceDeleted: 0, notes: [] as string[] };

  it("reports nothing found", () => {
    expect(fadeRemovalSummary(report)).toBe("No rendered fades found.");
  });

  it("counts cuts, silence and deleted mobs, with notes", () => {
    const note = "A1 at 1.000 s: fade-in replaced with 2 frames of silence (too little media handle)";
    expect(fadeRemovalSummary({ ...report, cuts: 3, silenced: 1, mobsDeleted: 27, notes: [note] })).toBe(
      `Deleted 4 rendered fades (3 cuts, 1 with silence); deleted 27 unused mobs.\n${note}`,
    );
  });
});
