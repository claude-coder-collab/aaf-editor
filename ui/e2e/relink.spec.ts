import { mkdirSync, writeFileSync } from "node:fs";
import { join } from "node:path";

import { expect, test } from "./editor";

test("relinks media to files of the same name in a chosen folder", async ({ editor }, testInfo) => {
  const { page, host } = editor;
  const folder = testInfo.outputPath("Moved Media");
  mkdirSync(join(folder, "Audio Files"), { recursive: true });
  for (const name of ["mono_01.wav", "mono_02.wav", "stereo_01.L.wav"]) writeFileSync(join(folder, "Audio Files", name), "x");
  await editor.open(editor.copy("protools/split_mono_linked.aaf"));
  host.folderPath = folder;
  await page.getByRole("button", { name: "Relink…" }).click();
  await expect(page.locator(".message.info")).toContainText("Relinked 3 of 21 media links to files in Moved Media.");
  await expect(page.locator(".message.info")).toContainText("and 13 more.");
  await expect(page.getByRole("tab", { name: /^History/ })).toHaveText(/^History\s*1$/);
});
