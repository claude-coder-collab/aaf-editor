import { hostCommand } from "./rpc";

/// Asks the user to confirm, natively where the host can (webview's macOS backend ignores `window.confirm`).
export async function ask(message: string, detail = "", ok = "OK"): Promise<boolean> {
  const answer = await hostCommand<boolean>("confirm", { message, detail, ok });
  return answer ?? confirm(detail ? `${message}\n\n${detail}` : message);
}

/// Asks for a line of text; null if cancelled. Native on macOS, where webview ignores `window.prompt`.
export async function askText(message: string, initial = ""): Promise<string | null> {
  const answer = await hostCommand<{ text?: string | null; fallback?: boolean }>("prompt", { message, initial });
  if (answer && !answer.fallback) return answer.text ?? null;
  return prompt(message, initial);
}
