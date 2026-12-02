import { hostCommand } from "./rpc";

const storageKey = (key: string) => `aaf-editor.${key}`;

/// Reads a saved user setting: from the host's settings file in the editor, from local storage in a plain browser.
export async function loadSetting(key: string): Promise<unknown> {
  if (window.aafHost) return (await hostCommand<unknown>("getSetting", { key })) ?? null;
  try {
    const text = localStorage.getItem(storageKey(key));
    return text === null ? null : (JSON.parse(text) as unknown);
  } catch {
    return null;
  }
}

/// Saves a user setting where `loadSetting` reads it.
export async function saveSetting(key: string, value: unknown): Promise<void> {
  if (window.aafHost) {
    await hostCommand("setSetting", { key, value });
    return;
  }
  try {
    localStorage.setItem(storageKey(key), JSON.stringify(value));
  } catch {
    return;
  }
}
