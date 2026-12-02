/// The dockable panel layout: panels live in one of three areas around the timeline editor (the centre), can be moved
/// between and within areas, hidden, and the areas themselves collapsed and resized.

export const panelIds = ["objects", "search", "properties", "diagnostics", "history"] as const;
export type PanelId = (typeof panelIds)[number];

export const areaIds = ["left", "right", "bottom"] as const;
export type AreaId = (typeof areaIds)[number];

export const panelLabels: Record<PanelId, string> = {
  objects: "Objects",
  search: "Search Results",
  properties: "Properties",
  diagnostics: "Diagnostics",
  history: "History",
};

export const areaLabels: Record<AreaId, string> = {
  left: "Left Sidebar",
  right: "Right Sidebar",
  bottom: "Bottom Panel",
};

export interface AreaState {
  /// Every panel docked here in tab order, hidden ones included so that showing them restores their place.
  panels: PanelId[];
  active: PanelId | null;
  /// Width of a sidebar or height of the bottom panel, in CSS pixels.
  size: number;
  /// False when the user collapsed the area.
  open: boolean;
}

export interface Layout {
  areas: Record<AreaId, AreaState>;
  hidden: PanelId[];
}

export const minimumSize: Record<AreaId, number> = { left: 160, right: 220, bottom: 80 };

export function defaultLayout(): Layout {
  return {
    areas: {
      left: { panels: ["objects"], active: "objects", size: 360, open: true },
      right: { panels: ["properties"], active: "properties", size: 440, open: true },
      bottom: { panels: ["search", "diagnostics", "history"], active: "diagnostics", size: 200, open: true },
    },
    hidden: [],
  };
}

const clone = (layout: Layout): Layout => ({
  areas: {
    left: { ...layout.areas.left, panels: [...layout.areas.left.panels] },
    right: { ...layout.areas.right, panels: [...layout.areas.right.panels] },
    bottom: { ...layout.areas.bottom, panels: [...layout.areas.bottom.panels] },
  },
  hidden: [...layout.hidden],
});

export function areaOf(layout: Layout, panel: PanelId): AreaId {
  return areaIds.find((a) => layout.areas[a].panels.includes(panel)) ?? "left";
}

/// The panels of `area` that are not hidden, in tab order.
export function visiblePanels(layout: Layout, area: AreaId): PanelId[] {
  return layout.areas[area].panels.filter((p) => !layout.hidden.includes(p));
}

/// True if `area` is on screen: open, with at least one panel to show.
export function areaShown(layout: Layout, area: AreaId): boolean {
  return layout.areas[area].open && visiblePanels(layout, area).length > 0;
}

/// True if `panel` is on screen, as its tab or its content.
export function panelShown(layout: Layout, panel: PanelId): boolean {
  return !layout.hidden.includes(panel) && areaShown(layout, areaOf(layout, panel));
}

/// The panel whose content `area` shows.
export function activePanel(layout: Layout, area: AreaId): PanelId | null {
  const visible = visiblePanels(layout, area);
  const active = layout.areas[area].active;
  return active !== null && visible.includes(active) ? active : (visible[0] ?? null);
}

/// Brings `panel` on screen and to the front of its area.
export function showPanel(layout: Layout, panel: PanelId): Layout {
  const next = clone(layout);
  const area = next.areas[areaOf(next, panel)];
  next.hidden = next.hidden.filter((p) => p !== panel);
  area.open = true;
  area.active = panel;
  return next;
}

export function hidePanel(layout: Layout, panel: PanelId): Layout {
  const next = clone(layout);
  if (!next.hidden.includes(panel)) next.hidden.push(panel);
  const area = next.areas[areaOf(next, panel)];
  if (area.active === panel) area.active = visiblePanels(next, areaOf(next, panel))[0] ?? null;
  return next;
}

/// What the View menu's item for `panel` does: hides a panel on screen, otherwise shows it.
export function togglePanel(layout: Layout, panel: PanelId): Layout {
  return panelShown(layout, panel) ? hidePanel(layout, panel) : showPanel(layout, panel);
}

/// Collapses a shown area or reopens a collapsed one; an area with no panel to show stays as it is.
export function toggleArea(layout: Layout, area: AreaId): Layout {
  if (visiblePanels(layout, area).length === 0) return layout;
  const next = clone(layout);
  next.areas[area].open = !next.areas[area].open;
  return next;
}

/// Docks `panel` in `area` before the visible panel at `index` (at the end if out of range), shows it and makes it
/// that area's front panel.
export function movePanel(layout: Layout, panel: PanelId, area: AreaId, index = Number.POSITIVE_INFINITY): Layout {
  const next = clone(layout);
  const from = areaOf(next, panel);
  next.areas[from].panels = next.areas[from].panels.filter((p) => p !== panel);
  if (next.areas[from].active === panel) next.areas[from].active = null;
  next.hidden = next.hidden.filter((p) => p !== panel);
  const visible = visiblePanels(next, area);
  const before = visible[Math.max(0, index)];
  const target = next.areas[area];
  const at = before === undefined ? target.panels.length : target.panels.indexOf(before);
  target.panels.splice(at, 0, panel);
  target.active = panel;
  target.open = true;
  if (next.areas[from].active === null) next.areas[from].active = visiblePanels(next, from)[0] ?? null;
  return next;
}

export function resizeArea(layout: Layout, area: AreaId, size: number): Layout {
  const next = clone(layout);
  next.areas[area].size = Math.max(minimumSize[area], Math.round(size));
  return next;
}

const isPanel = (value: unknown): value is PanelId => typeof value === "string" && (panelIds as readonly string[]).includes(value);

/// Reads a saved layout, keeping what is valid: unknown or repeated panels are dropped and missing ones docked where
/// the default layout has them, so a layout saved by another version still works.
export function parseLayout(value: unknown): Layout {
  const fallback = defaultLayout();
  if (typeof value !== "object" || value === null) return fallback;
  const saved = value as { areas?: Record<string, Partial<AreaState>>; hidden?: unknown };
  const seen = new Set<PanelId>();
  const layout = clone(fallback);
  for (const area of areaIds) {
    const source = saved.areas?.[area];
    const state = layout.areas[area];
    const panels = Array.isArray(source?.panels) ? source.panels.filter(isPanel).filter((p) => !seen.has(p) && seen.add(p)) : null;
    state.panels = panels ?? [];
    state.active = isPanel(source?.active) ? source.active : null;
    if (typeof source?.size === "number" && Number.isFinite(source.size)) state.size = Math.max(minimumSize[area], Math.round(source.size));
    if (typeof source?.open === "boolean") state.open = source.open;
  }
  for (const panel of panelIds) {
    if (!seen.has(panel)) layout.areas[areaOf(fallback, panel)].panels.push(panel);
  }
  for (const area of areaIds) {
    const state = layout.areas[area];
    if (state.active !== null && !state.panels.includes(state.active)) state.active = null;
  }
  layout.hidden = Array.isArray(saved.hidden) ? [...new Set(saved.hidden.filter(isPanel))] : [];
  return layout;
}
