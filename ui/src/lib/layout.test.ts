import { describe, expect, it } from "vitest";

import { activePanel, areaOf, areaShown, defaultLayout, hidePanel, movePanel, panelIds, panelShown, parseLayout, resizeArea, showPanel, toggleArea, togglePanel, visiblePanels } from "./layout";

describe("layout", () => {
  it("docks every panel exactly once by default", () => {
    const layout = defaultLayout();
    const docked = Object.values(layout.areas).flatMap((a) => a.panels);
    expect([...docked].sort()).toEqual([...panelIds].sort());
    for (const panel of panelIds) expect(panelShown(layout, panel)).toBe(true);
  });

  it("hides a panel and brings the next one to the front", () => {
    const layout = hidePanel(showPanel(defaultLayout(), "search"), "search");
    expect(panelShown(layout, "search")).toBe(false);
    expect(activePanel(layout, "bottom")).toBe("diagnostics");
    expect(layout.areas.bottom.panels).toContain("search");
  });

  it("shows a hidden panel where it was and reopens its area", () => {
    let layout = hidePanel(defaultLayout(), "history");
    layout = toggleArea(layout, "bottom");
    expect(areaShown(layout, "bottom")).toBe(false);
    layout = togglePanel(layout, "history");
    expect(areaShown(layout, "bottom")).toBe(true);
    expect(activePanel(layout, "bottom")).toBe("history");
    expect(visiblePanels(layout, "bottom")).toEqual(["search", "diagnostics", "history"]);
  });

  it("toggling a panel in a collapsed area shows it rather than hiding it", () => {
    const layout = togglePanel(toggleArea(defaultLayout(), "right"), "properties");
    expect(panelShown(layout, "properties")).toBe(true);
  });

  it("collapses an area only while it has a panel to show", () => {
    const empty = hidePanel(defaultLayout(), "properties");
    expect(areaShown(empty, "right")).toBe(false);
    expect(toggleArea(empty, "right")).toBe(empty);
  });

  it("moves a panel to another area at a position among the visible tabs", () => {
    let layout = hidePanel(defaultLayout(), "diagnostics");
    layout = movePanel(layout, "properties", "bottom", 1);
    expect(visiblePanels(layout, "bottom")).toEqual(["search", "properties", "history"]);
    expect(areaOf(layout, "properties")).toBe("bottom");
    expect(activePanel(layout, "bottom")).toBe("properties");
    expect(layout.areas.right.panels).toEqual([]);
    expect(areaShown(layout, "right")).toBe(false);
  });

  it("reorders within an area and appends past the end", () => {
    let layout = movePanel(defaultLayout(), "search", "bottom");
    expect(layout.areas.bottom.panels).toEqual(["diagnostics", "history", "search"]);
    layout = movePanel(layout, "search", "bottom", 0);
    expect(layout.areas.bottom.panels).toEqual(["search", "diagnostics", "history"]);
  });

  it("gives the source area a new front panel and shows a moved hidden panel", () => {
    let layout = showPanel(defaultLayout(), "search");
    layout = hidePanel(layout, "history");
    layout = movePanel(layout, "search", "left");
    expect(activePanel(layout, "bottom")).toBe("diagnostics");
    layout = movePanel(layout, "history", "left", 0);
    expect(panelShown(layout, "history")).toBe(true);
    expect(visiblePanels(layout, "left")).toEqual(["history", "objects", "search"]);
  });

  it("keeps sizes above a minimum", () => {
    expect(resizeArea(defaultLayout(), "left", 10).areas.left.size).toBe(160);
    expect(resizeArea(defaultLayout(), "bottom", 300.4).areas.bottom.size).toBe(300);
  });

  it("does not change the layout it is given", () => {
    const layout = defaultLayout();
    movePanel(layout, "objects", "right");
    hidePanel(layout, "history");
    expect(layout).toEqual(defaultLayout());
  });

  it("round-trips through JSON", () => {
    const layout = toggleArea(hidePanel(movePanel(defaultLayout(), "history", "left", 0), "search"), "right");
    expect(parseLayout(JSON.parse(JSON.stringify(layout)))).toEqual(layout);
  });

  it("repairs saved layouts that are missing, repeat or invent panels", () => {
    expect(parseLayout(null)).toEqual(defaultLayout());
    expect(parseLayout("nonsense")).toEqual(defaultLayout());
    const layout = parseLayout({
      areas: { left: { panels: ["objects", "objects", "timeline", "properties"], active: "timeline", size: -5, open: "yes" }, right: { panels: ["properties"] } },
      hidden: ["history", "history", "nope"],
    });
    expect(layout.areas.left).toEqual({ panels: ["objects", "properties"], active: null, size: 160, open: true });
    expect(layout.areas.right.panels).toEqual([]);
    expect(layout.areas.bottom.panels).toEqual(["search", "diagnostics", "history"]);
    expect(layout.hidden).toEqual(["history"]);
  });
});
