import { describe, expect, it } from "vitest";

import { batchProcesses } from "./batch";
import { defaultLayout, hidePanel, toggleArea } from "./layout";
import { buildMenus as build, itemForShortcut, matchesShortcut } from "./menus";

const buildMenus = (state: Parameters<typeof build>[0], batch: typeof batchProcesses, layout = defaultLayout()) => build(state, batch, layout);

const closed = { open: false, busy: false, canUndo: false, canRedo: false };

describe("buildMenus", () => {
  it("has File, Edit, View and Batch menus with every batch process", () => {
    const menus = buildMenus(closed, batchProcesses);
    expect(menus.map((m) => m.id)).toEqual(["file", "edit", "view", "batch"]);
    expect(menus[3]?.items.map((i) => i.id)).toEqual(batchProcesses.map((p) => `batch:${p.id}`));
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

  it("checks the panels and areas on screen", () => {
    const view = (layout = defaultLayout()) => buildMenus({ ...closed, open: true }, batchProcesses, layout).find((m) => m.id === "view")!.items;
    const item = (items: ReturnType<typeof view>, id: string) => items.find((i) => i.id === id);
    expect(item(view(), "panel:history")).toMatchObject({ checked: true, enabled: true });
    expect(item(view(hidePanel(defaultLayout(), "history")), "panel:history")?.checked).toBe(false);
    const collapsed = view(toggleArea(defaultLayout(), "bottom"));
    expect(item(collapsed, "area:bottom")?.checked).toBe(false);
    expect(item(collapsed, "panel:diagnostics")?.checked).toBe(false);
    expect(item(view(hidePanel(defaultLayout(), "properties")), "area:right")).toMatchObject({ checked: false, enabled: false });
    expect(item(buildMenus(closed, batchProcesses).find((m) => m.id === "view")!.items, "resetLayout")?.enabled).toBe(true);
  });
});

describe("shortcuts", () => {
  const key = (key: string, mods: { ctrl?: boolean; meta?: boolean; shift?: boolean; alt?: boolean } = {}, code = "") => ({ key, code, ctrlKey: mods.ctrl ?? false, metaKey: mods.meta ?? false, shiftKey: mods.shift ?? false, altKey: mods.alt ?? false });

  it("matches the primary modifier as Command or Ctrl and requires the exact modifiers", () => {
    expect(matchesShortcut(key("s", { meta: true }), "CmdOrCtrl+S")).toBe(true);
    expect(matchesShortcut(key("s", { ctrl: true }), "CmdOrCtrl+S")).toBe(true);
    expect(matchesShortcut(key("S", { ctrl: true, shift: true }), "CmdOrCtrl+S")).toBe(false);
    expect(matchesShortcut(key("S", { ctrl: true, shift: true }), "CmdOrCtrl+Shift+S")).toBe(true);
    expect(matchesShortcut(key("s"), "CmdOrCtrl+S")).toBe(false);
  });

  it("uses the physical key when Alt changes the character", () => {
    expect(matchesShortcut(key("∫", { meta: true, alt: true }, "KeyB"), "CmdOrCtrl+Alt+B")).toBe(true);
    expect(matchesShortcut(key("b", { meta: true }, "KeyB"), "CmdOrCtrl+Alt+B")).toBe(false);
  });

  it("finds the enabled menu item for a key press", () => {
    const menus = buildMenus({ ...closed, open: true }, batchProcesses);
    expect(itemForShortcut(menus, key("j", { ctrl: true }))?.id).toBe("area:bottom");
    expect(itemForShortcut(menus, key("s", { ctrl: true }))?.id).toBe("save");
    expect(itemForShortcut(buildMenus(closed, batchProcesses), key("s", { ctrl: true }))).toBeUndefined();
  });
});
