import { describe, expect, it } from "vitest";

import { batchProcesses } from "./batch";
import { buildMenus } from "./menus";

const closed = { open: false, busy: false, canUndo: false, canRedo: false };

describe("buildMenus", () => {
  it("has File, Edit and Batch menus with every batch process", () => {
    const menus = buildMenus(closed, batchProcesses);
    expect(menus.map((m) => m.id)).toEqual(["file", "edit", "batch"]);
    expect(menus[2]?.items.map((i) => i.id)).toEqual(batchProcesses.map((p) => `batch:${p.id}`));
  });

  it("disables document items while no file is open or a request runs", () => {
    const enabled = (state: Parameters<typeof buildMenus>[0], id: string) =>
      buildMenus(state, batchProcesses)
        .flatMap((m) => m.items)
        .find((i) => i.id === id)?.enabled;
    expect(enabled(closed, "open")).toBe(true);
    expect(enabled(closed, "save")).toBe(false);
    expect(enabled(closed, "batch:removeSampleAccurateEdits")).toBe(false);
    expect(enabled({ ...closed, open: true }, "save")).toBe(true);
    expect(enabled({ ...closed, open: true, busy: true }, "save")).toBe(false);
    expect(enabled({ ...closed, open: true, busy: true }, "open")).toBe(false);
  });

  it("disables Undo and Redo when there is nothing to undo or redo", () => {
    const enabled = (state: Parameters<typeof buildMenus>[0], id: string) => buildMenus(state, batchProcesses)[1]?.items.find((i) => i.id === id)?.enabled;
    expect(enabled({ ...closed, open: true }, "undo")).toBe(false);
    expect(enabled({ ...closed, open: true }, "redo")).toBe(false);
    expect(enabled({ ...closed, open: true, canUndo: true }, "undo")).toBe(true);
    expect(enabled({ ...closed, open: true, canUndo: true }, "redo")).toBe(false);
    expect(enabled({ ...closed, open: true, canRedo: true }, "redo")).toBe(true);
    expect(enabled({ ...closed, open: true, canUndo: true, busy: true }, "undo")).toBe(false);
    expect(enabled({ ...closed, open: true, editingText: true }, "undo")).toBe(true);
    expect(enabled({ ...closed, open: true, editingText: true }, "redo")).toBe(true);
  });

  it("names the undo and redo steps", () => {
    const edit = buildMenus({ open: true, busy: false, canUndo: true, canRedo: true, undo: "Lift", redo: "Trim" }, batchProcesses)[1]!;
    expect(edit.items[0]?.label).toBe("Undo Lift");
    expect(edit.items[1]?.label).toBe("Redo Trim");
    expect(buildMenus(closed, batchProcesses)[1]?.items[0]?.label).toBe("Undo");
  });
});
