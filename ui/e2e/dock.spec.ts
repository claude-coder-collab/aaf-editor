import type { Locator, Page } from "@playwright/test";

import { expect, test } from "./editor";

const area = (page: Page, name: string) => page.getByRole("region", { name });
const tab = (scope: Page | Locator, name: string) => scope.getByRole("tab", { name: new RegExp(`^${name}`) });

async function drag(page: Page, from: Locator, to: { x: number; y: number }) {
  const box = (await from.boundingBox())!;
  await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2);
  await page.mouse.down();
  await page.mouse.move(box.x + box.width / 2 + 20, box.y + box.height / 2, { steps: 3 });
  await page.mouse.move(to.x, to.y, { steps: 8 });
  await page.mouse.up();
}

const centreOf = async (locator: Locator) => {
  const box = (await locator.boundingBox())!;
  return { x: box.x + box.width / 2, y: box.y + box.height / 2 };
};

async function viewMenu(page: Page, item: string) {
  await page.getByRole("button", { name: "View ▾" }).click();
  await page.getByRole("menuitemcheckbox", { name: item }).or(page.getByRole("menuitem", { name: item })).click();
}

test("drags a panel to another area and back into a tab position", async ({ editor }) => {
  const { page } = editor;
  await editor.open(editor.copy("protools/multichannel_wav.aaf"));
  await expect(tab(area(page, "Right Sidebar"), "Properties")).toBeVisible();

  await drag(page, tab(page, "History"), await centreOf(area(page, "Left Sidebar")));
  await expect(tab(area(page, "Left Sidebar"), "History")).toHaveAttribute("aria-selected", "true");
  await expect(tab(area(page, "Bottom Panel"), "History")).toHaveCount(0);

  const objects = (await tab(area(page, "Left Sidebar"), "Objects").boundingBox())!;
  await drag(page, tab(page, "History"), { x: objects.x + 2, y: objects.y + objects.height / 2 });
  await expect(area(page, "Left Sidebar").getByRole("tab")).toHaveText([/^History/, /^Objects$/]);

  await drag(page, tab(page, "Properties"), await centreOf(area(page, "Bottom Panel")));
  await expect(area(page, "Right Sidebar")).toHaveCount(0);
  await expect(tab(area(page, "Bottom Panel"), "Properties")).toHaveAttribute("aria-selected", "true");
});

test("docks a panel into a collapsed area through its drop zone", async ({ editor }) => {
  const { page } = editor;
  await editor.open(editor.copy("protools/multichannel_wav.aaf"));
  await page.getByRole("tab", { name: "Properties" }).locator("..").getByRole("button", { name: "Hide Properties" }).click();
  await expect(area(page, "Right Sidebar")).toHaveCount(0);

  const history = tab(page, "History");
  const box = (await history.boundingBox())!;
  await page.mouse.move(box.x + 10, box.y + 5);
  await page.mouse.down();
  await page.mouse.move(box.x + 40, box.y - 40, { steps: 4 });
  const zone = page.locator(".zone.right");
  await expect(zone).toBeVisible();
  const target = await centreOf(zone);
  await page.mouse.move(target.x, target.y, { steps: 6 });
  await expect(zone).toHaveClass(/target/);
  await page.mouse.up();
  await expect(area(page, "Right Sidebar").getByRole("tab")).toHaveText([/^History/]);
});

test("hides and shows panels and areas from the View menu and shortcuts", async ({ editor }) => {
  const { page } = editor;
  await editor.open(editor.copy("protools/multichannel_wav.aaf"));

  await viewMenu(page, "Diagnostics");
  await expect(tab(page, "Diagnostics")).toHaveCount(0);
  await viewMenu(page, "Diagnostics");
  await expect(tab(area(page, "Bottom Panel"), "Diagnostics")).toHaveAttribute("aria-selected", "true");

  await page.keyboard.press("ControlOrMeta+j");
  await expect(area(page, "Bottom Panel")).toHaveCount(0);
  await page.getByRole("button", { name: "View ▾" }).click();
  await expect(page.getByRole("menuitemcheckbox", { name: "Bottom Panel" })).toHaveAttribute("aria-checked", "false");
  await expect(page.getByRole("menuitemcheckbox", { name: "History" })).toHaveAttribute("aria-checked", "false");
  await page.getByRole("menuitemcheckbox", { name: "History" }).click();
  await expect(tab(area(page, "Bottom Panel"), "History")).toHaveAttribute("aria-selected", "true");

  await page.keyboard.press("ControlOrMeta+b");
  await expect(area(page, "Left Sidebar")).toHaveCount(0);
  await viewMenu(page, "Reset Layout");
  await expect(area(page, "Left Sidebar")).toBeVisible();
});

test("searching and validating bring their panels to the front", async ({ editor }) => {
  const { page } = editor;
  await editor.open(editor.copy("protools/multichannel_wav.aaf"));
  await page.locator("#search").fill("Mob");
  await page.locator("#search").press("Enter");
  await expect(tab(page, "Search Results")).toHaveAttribute("aria-selected", "true");
  await expect(page.locator(".results .result").first()).toBeVisible();
  await tab(page, "Diagnostics").click();
  await page.getByRole("button", { name: "Validate" }).click();
  await expect(page.locator(".diagnostics header")).toContainText("errors");
});

test("resizes an area and keeps the layout after a reload", async ({ editor }) => {
  const { page, host } = editor;
  await editor.open(editor.copy("protools/multichannel_wav.aaf"));
  const left = area(page, "Left Sidebar");
  const before = (await left.boundingBox())!.width;
  const splitter = page.getByRole("separator", { name: "Resize Left Sidebar" });
  const handle = await centreOf(splitter);
  await page.mouse.move(handle.x, handle.y);
  await page.mouse.down();
  await page.mouse.move(handle.x + 120, handle.y, { steps: 6 });
  await page.mouse.up();
  await expect.poll(async () => (await left.boundingBox())!.width).toBeGreaterThan(before + 100);

  await drag(page, tab(page, "History"), await centreOf(area(page, "Right Sidebar")));
  await expect.poll(() => (host.settings.layout as { areas?: { right?: { panels?: string[] } } } | undefined)?.areas?.right?.panels).toEqual(["properties", "history"]);

  await page.reload();
  await expect(tab(area(page, "Right Sidebar"), "History")).toBeVisible();
  await expect.poll(async () => (await area(page, "Left Sidebar").boundingBox())!.width).toBeGreaterThan(before + 100);
});
