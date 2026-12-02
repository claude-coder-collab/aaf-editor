import type { BatchProcess } from "./batch";
import { areaIds, areaLabels, areaShown, panelIds, panelLabels, panelShown, visiblePanels, type Layout } from "./layout";

export interface MenuItem {
  /// Sent back by the host when chosen; empty for a separator.
  id: string;
  label: string;
  shortcut?: string;
  enabled: boolean;
  /// Present for an item shown with a check mark when true.
  checked?: boolean;
}

export interface MenuModel {
  /// "file" and "edit" get the platform's standard items from the host.
  id: string;
  label: string;
  items: MenuItem[];
}

export interface MenuState {
  open: boolean;
  busy: boolean;
  canUndo: boolean;
  canRedo: boolean;
  undo?: string | null;
  redo?: string | null;
  /// A text field has focus: Undo and Redo then edit its text, so they stay enabled.
  editingText?: boolean;
}

const areaShortcuts = { left: "CmdOrCtrl+B", right: "CmdOrCtrl+Alt+B", bottom: "CmdOrCtrl+J" } as const;

const separator: MenuItem = { id: "", label: "", enabled: true };

/// The application's menus, which the host shows as the native menu bar.
export function buildMenus(state: MenuState, batch: BatchProcess[], layout: Layout): MenuModel[] {
  const idle = !state.busy;
  const doc = state.open && idle;
  return [
    {
      id: "file",
      label: "File",
      items: [
        { id: "open", label: "Open…", shortcut: "CmdOrCtrl+O", enabled: idle },
        separator,
        { id: "save", label: "Save", shortcut: "CmdOrCtrl+S", enabled: doc },
        { id: "saveAs", label: "Save As…", shortcut: "CmdOrCtrl+Shift+S", enabled: doc },
        separator,
        { id: "close", label: "Close", shortcut: "CmdOrCtrl+W", enabled: idle },
      ],
    },
    {
      id: "edit",
      label: "Edit",
      items: [
        { id: "undo", label: state.canUndo && state.undo ? `Undo ${state.undo}` : "Undo", shortcut: "CmdOrCtrl+Z", enabled: idle && (state.canUndo || (state.editingText ?? false)) },
        { id: "redo", label: state.canRedo && state.redo ? `Redo ${state.redo}` : "Redo", shortcut: "CmdOrCtrl+Shift+Z", enabled: idle && (state.canRedo || (state.editingText ?? false)) },
        separator,
        { id: "find", label: "Find…", shortcut: "CmdOrCtrl+F", enabled: state.open },
      ],
    },
    {
      id: "view",
      label: "View",
      items: [
        ...panelIds.map((p) => ({ id: `panel:${p}`, label: panelLabels[p], enabled: state.open, checked: state.open && panelShown(layout, p) })),
        separator,
        ...areaIds.map((a) => ({ id: `area:${a}`, label: areaLabels[a], shortcut: areaShortcuts[a], enabled: state.open && visiblePanels(layout, a).length > 0, checked: state.open && areaShown(layout, a) })),
        separator,
        { id: "resetLayout", label: "Reset Layout", enabled: true },
      ],
    },
    {
      id: "batch",
      label: "Batch",
      items: batch.map((p) => ({ id: `batch:${p.id}`, label: p.label, enabled: doc })),
    },
  ];
}

/// True if `event` is the key press `shortcut` names ("CmdOrCtrl+Shift+S" style); Command and Ctrl both count as the
/// primary modifier.
export function matchesShortcut(event: Pick<KeyboardEvent, "key" | "code" | "ctrlKey" | "metaKey" | "shiftKey" | "altKey">, shortcut: string): boolean {
  const parts = shortcut.split("+");
  const key = parts.pop()?.toLowerCase();
  if (!key) return false;
  const primary = parts.includes("CmdOrCtrl");
  if (primary !== (event.ctrlKey || event.metaKey) || parts.includes("Shift") !== event.shiftKey || parts.includes("Alt") !== event.altKey) return false;
  const pressed = /^Key[A-Z]$|^Digit[0-9]$/.test(event.code) ? event.code.slice(-1).toLowerCase() : event.key.toLowerCase();
  return pressed === key;
}

/// The enabled item whose shortcut `event` is.
export function itemForShortcut(menus: MenuModel[], event: Parameters<typeof matchesShortcut>[0]): MenuItem | undefined {
  return menus.flatMap((m) => m.items).find((i) => i.enabled && i.shortcut !== undefined && matchesShortcut(event, i.shortcut));
}
