import { expect, test } from "./editor";

test("removes sample-accurate edits from the Batch menu and undoes it", async ({ editor }) => {
  const { page } = editor;
  await editor.open(editor.copy("protools/multichannel_wav.aaf"));
  const rendered = () =>
    page.evaluate(() => (window.__aafTimeline?.tracks() ?? []).flatMap((t) => t.items.filter((i) => i.rendered === "seam" || i.rendered === "region")).length);
  await expect.poll(rendered).toBe(17);
  await page.getByRole("button", { name: "Batch" }).click();
  await page.getByRole("menuitem", { name: "Remove sample-accurate edits" }).click();
  await expect(page.locator(".message.info")).toContainText("Removed 17 sample-accurate edits (10 cuts, 7 silenced); deleted 180 unused mobs.");
  await expect.poll(rendered).toBe(0);
  await expect(page.getByRole("menuitem")).toHaveCount(0);
  await page.getByRole("button", { name: "Undo" }).click();
  await expect.poll(rendered).toBe(17);
});

test("converts rendered fades to audio dissolves from the Batch menu", async ({ editor }) => {
  const { page } = editor;
  await editor.open(editor.copy("protools/multichannel_frame_aligned.aaf"));
  const count = (kind: "fades" | "transitions") =>
    page.evaluate(
      (k) =>
        (window.__aafTimeline?.tracks() ?? []).flatMap((t) =>
          t.items.filter((i) => (k === "fades" ? i.rendered === "crossfade" || i.rendered === "fadeIn" || i.rendered === "fadeOut" : i.kind === "transition")),
        ).length,
      kind,
    );
  await expect.poll(() => count("fades")).toBe(3);
  await page.getByRole("button", { name: "Batch" }).click();
  await page.getByRole("menuitem", { name: "Convert rendered fades to audio dissolves" }).click();
  await expect(page.locator(".message.info")).toContainText("Converted 3 of 3 rendered fades to audio dissolves; deleted 27 unused mobs.");
  await expect.poll(() => count("fades")).toBe(0);
  await expect.poll(() => count("transitions")).toBe(3);
});

test("deletes rendered fades from the Batch menu", async ({ editor }) => {
  const { page } = editor;
  await editor.open(editor.copy("protools/multichannel_frame_aligned.aaf"));
  const fades = () => page.evaluate(() => (window.__aafTimeline?.tracks() ?? []).flatMap((t) => t.items.filter((i) => i.rendered !== undefined && i.rendered !== "none")).length);
  await expect.poll(fades).toBe(3);
  await page.getByRole("button", { name: "Batch" }).click();
  await page.getByRole("menuitem", { name: "Delete rendered fades" }).click();
  await expect(page.locator(".message.info")).toContainText("Deleted 3 rendered fades (3 cuts); deleted 27 unused mobs.");
  await expect.poll(fades).toBe(0);
});

test("shows a progress bar while a batch process runs", async ({ editor }) => {
  const { page, host } = editor;
  await editor.open(editor.copy("protools/multichannel_wav.aaf"));
  host.delay = { match: "removeSampleAccurateEdits", ms: 1500 };
  await page.getByRole("button", { name: "Batch" }).click();
  await page.getByRole("menuitem", { name: "Remove sample-accurate edits" }).click();
  const bar = page.getByRole("progressbar", { name: "Working" });
  await expect(bar).toBeVisible();
  await expect.poll(() => bar.evaluate((e) => Number(getComputedStyle(e).opacity))).toBe(1);
  await expect(bar).toHaveCount(0, { timeout: 10000 });
  await expect(page.locator(".message.info")).toContainText("Removed 17 sample-accurate edits");
});
