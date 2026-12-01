import type { BatchProcess } from "./batch";

export interface MenuItem {
  /// Sent back by the host when chosen; empty for a separator.
  id: string;
  label: string;
  shortcut?: string;
  enabled: boolean;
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

const separator: MenuItem = { id: "", label: "", enabled: true };

/// The application's menus, which the host shows as the native menu bar.
export function buildMenus(state: MenuState, batch: BatchProcess[]): MenuModel[] {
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
      id: "batch",
      label: "Batch",
      items: batch.map((p) => ({ id: `batch:${p.id}`, label: p.label, enabled: doc })),
    },
  ];
}
