<script lang="ts">
  import { onMount } from "svelte";

  import { batchProcesses } from "./lib/batch";
  import { ask } from "./lib/dialogs";
  import { areaIds, defaultLayout, panelIds, parseLayout, showPanel, toggleArea, togglePanel, type Layout } from "./lib/layout";
  import { buildMenus, itemForShortcut } from "./lib/menus";
  import { loadSetting, saveSetting } from "./lib/settings";
  import { keepTabs, mainComposition } from "./lib/timelineTabs";
  import DiagnosticsPanel from "./lib/components/DiagnosticsPanel.svelte";
  import Dock from "./lib/components/Dock.svelte";
  import HistoryPanel from "./lib/components/HistoryPanel.svelte";
  import Menu from "./lib/components/Menu.svelte";
  import PropertyPanel from "./lib/components/PropertyPanel.svelte";
  import TimelineView from "./lib/components/TimelineView.svelte";
  import TreeView from "./lib/components/TreeView.svelte";
  import { hostCommand, hostTransport, RpcClient, type ChangeSet, type Diagnostic, type DocInfo, type MobSummary, type ObjectInfo, type SearchHit } from "./lib/rpc";
  import { runSmokeTest } from "./lib/smoke";
  import { TreeModel } from "./lib/tree";

  const transport = hostTransport();
  const client = transport ? new RpcClient(transport) : null;

  let info = $state<DocInfo>({ open: false });
  let tree = $state<TreeModel | null>(null);
  let treeVersion = $state(0);
  let selected = $state<number | null>(null);
  let object = $state<ObjectInfo | null>(null);
  let diagnostics = $state<Diagnostic[] | null>(null);
  let history = $state<{ items: string[]; position: number }>({ items: [], position: 0 });
  let message = $state<{ text: string; kind: "error" | "info" } | null>(null);
  let query = $state("");
  let results = $state<SearchHit[]>([]);
  let busy = $state(false);
  let treeView: TreeView | undefined = $state();
  let mobs = $state<MobSummary[]>([]);
  let timelines = $state<number[]>([]);
  let activeTimeline = $state<number | null>(null);
  /// The main composition's tab is always open (see `mainComposition`).
  const mainTimeline = $derived(mainComposition(mobs));
  /// Set once the host shows a native menu bar; then the in-window toolbar buttons are not needed.
  let nativeMenu = $state<{ nativeShortcuts: boolean } | null>(null);
  let editingText = $state(false);
  let layout = $state<Layout>(defaultLayout());
  let layoutLoaded = false;
  let layoutSave: ReturnType<typeof setTimeout> | undefined;

  const menus = $derived(buildMenus({ open: info.open, busy, canUndo: info.canUndo ?? false, canRedo: info.canRedo ?? false, undo: info.undo, redo: info.redo, editingText }, batchProcesses, layout));
  const badges = $derived({
    history: String(history.items.length),
    search: results.length > 0 ? String(results.length) : undefined,
    diagnostics: diagnostics ? String(diagnostics.filter((d) => d.severity !== "info").length) : undefined,
  });
  const viewMenu = $derived(menus.find((m) => m.id === "view")?.items ?? []);

  $effect(() => {
    void hostCommand<{ nativeShortcuts: boolean }>("setMenu", { menus, guardClose: info.open && (info.dirty ?? false) }).then((result) => (nativeMenu = result));
  });

  /// True if the user lets unsaved changes go (or there are none).
  async function discardChanges(action: string): Promise<boolean> {
    if (!info.open || !info.dirty) return true;
    return ask(`Discard unsaved changes to ${info.name}?`, `${action} will lose the changes that have not been saved.`, "Discard");
  }

  async function close() {
    if (!client) return;
    if (!info.open) {
      await quit();
      return;
    }
    if (!(await discardChanges("Closing the file"))) return;
    await guard(async () => {
      await reloadDocument(await client.close());
      await hostCommand("setTitle", { title: "AAF Editor" });
    });
  }

  async function quit() {
    if (!(await discardChanges("Quitting"))) return;
    await hostCommand("quit", { code: 0 });
  }

  const inTextField = () => document.activeElement instanceof HTMLInputElement || document.activeElement instanceof HTMLTextAreaElement;
  const trackFocus = () => queueMicrotask(() => (editingText = inTextField()));

  /// Applies a layout change and saves it shortly after the last of a burst of changes (a splitter drag).
  function setLayout(next: Layout) {
    layout = next;
    if (!layoutLoaded) return;
    clearTimeout(layoutSave);
    layoutSave = setTimeout(() => void saveSetting("layout", next), 400);
  }

  function menu(id: string) {
    const panel = panelIds.find((p) => id === `panel:${p}`);
    const area = areaIds.find((a) => id === `area:${a}`);
    if (panel) setLayout(togglePanel(layout, panel));
    else if (area) setLayout(toggleArea(layout, area));
    else if (id === "resetLayout") setLayout(defaultLayout());
    else if (id.startsWith("batch:")) void runBatch(id.slice("batch:".length));
    else if (id === "open") void open();
    else if (id === "save") void save();
    else if (id === "saveAs") void save(true);
    else if (id === "close") void close();
    else if (id === "quit") void quit();
    else if (id === "undo") inTextField() ? document.execCommand("undo") : void undo();
    else if (id === "redo") inTextField() ? document.execCommand("redo") : void redo();
    else if (id === "find") document.getElementById("search")?.focus();
  }

  function notify(text: string, kind: "error" | "info" = "error") {
    message = { text, kind };
    if (kind === "info" && !text.includes("\n")) setTimeout(() => message?.text === text && (message = null), 3000);
  }

  async function guard(action: () => Promise<unknown>) {
    try {
      busy = true;
      await action();
    } catch (e) {
      notify(e instanceof Error ? e.message : String(e));
    } finally {
      busy = false;
    }
  }

  async function reloadDocument(next: DocInfo) {
    info = next;
    diagnostics = null;
    selected = null;
    object = null;
    results = [];
    if (!client || !next.open) {
      tree = null;
      return;
    }
    const model = new TreeModel((id, offset, limit) => client.children(id, offset, limit));
    await model.init();
    tree = model;
    treeVersion++;
    history = await client.history();
    mobs = await client.mobs();
    timelines = keepTabs([], mobs, mainComposition(mobs));
    activeTimeline = timelines[0] ?? null;
    if (next.header !== null && next.header !== undefined) await select(next.header, true);
    await hostCommand("setTitle", { title: `${next.name ?? "AAF Editor"} — AAF Editor` });
  }

  async function select(id: number, reveal = false) {
    if (!client) return;
    selected = id;
    object = await client.object(id);
    if (reveal && tree) {
      await tree.reveal(await client.path(id));
      treeVersion++;
      queueMicrotask(() => treeView?.scrollToSelected());
    }
  }

  function openTimeline(mob: number) {
    if (!timelines.includes(mob)) timelines = [...timelines, mob];
    activeTimeline = mob;
  }

  function closeTimeline(mob: number) {
    if (mob === mainTimeline) return;
    timelines = timelines.filter((t) => t !== mob);
    if (activeTimeline === mob) activeTimeline = timelines.at(-1) ?? null;
  }

  const mobName = (id: number) => mobs.find((m) => m.id === id)?.name || `Mob ${id}`;

  async function applyChanges(changes: ChangeSet, mobsChanged: boolean) {
    if (!client) return;
    if (mobsChanged) {
      mobs = await client.mobs();
      timelines = keepTabs(timelines, mobs, mainComposition(mobs));
      if (activeTimeline === null || !timelines.includes(activeTimeline)) activeTimeline = timelines[0] ?? null;
    }
    if (tree) {
      await tree.refresh(changes.objects);
      treeVersion++;
    }
    history = await client.history();
    if (selected !== null) {
      const current = await client.object(selected);
      if (current.attached || current.id === 0) {
        object = current;
      } else {
        selected = null;
        object = null;
      }
    }
  }

  async function open(path?: string) {
    if (!client) return;
    const target = path ?? (await hostCommand<string | null>("openDialog"));
    if (!target) return;
    if (!(await discardChanges(`Opening ${fileName(target)}`))) return;
    await guard(async () => reloadDocument(await client.open(target)));
  }

  const fileName = (path: string) => path.split(/[\\/]/).pop() ?? path;

  let dragging = $state(false);
  let dragTimer: ReturnType<typeof setTimeout> | undefined;

  /// WebView2 (Windows) opens a dropped file by navigating to it, which the host intercepts, so the page must leave
  /// the drop alone there. WebKit (macOS, Linux) only lets the host see the drop if the page accepts it.
  const nativeNavigationDrop = typeof (window as { chrome?: { webview?: unknown } }).chrome?.webview !== "undefined";

  /// Shows the drop hint while files are dragged over the window; the host reads the dropped file natively and calls
  /// window.__aafOpenFile.
  function dragOver(event: DragEvent) {
    if (!event.dataTransfer?.types.includes("Files")) return;
    if (!nativeNavigationDrop) {
      event.preventDefault();
      event.dataTransfer.dropEffect = "copy";
    }
    dragging = true;
    clearTimeout(dragTimer);
    dragTimer = setTimeout(() => (dragging = false), 600);
  }

  function dropped(event: DragEvent) {
    if (!event.dataTransfer?.types.includes("Files")) return;
    if (!nativeNavigationDrop) event.preventDefault();
    dragging = false;
  }

  async function save(as = false) {
    if (!client || !info.open) return;
    await guard(async () => {
      if (as) {
        const target = await hostCommand<string | null>("saveDialog", { suggested: info.path });
        if (!target) return;
        info = await client.saveAs(target);
      } else {
        info = await client.save();
      }
      notify(`Saved ${info.name}`, "info");
      await hostCommand("setTitle", { title: `${info.name} — AAF Editor` });
    });
  }

  const undo = () => client && info.canUndo && guard(() => client.undo());
  const redo = () => client && info.canRedo && guard(() => client.redo());
  const validate = () =>
    client &&
    info.open &&
    guard(async () => {
      diagnostics = await client.validate();
      setLayout(showPanel(layout, "diagnostics"));
    });

  async function goto(position: number) {
    if (!client) return;
    await guard(async () => {
      while (history.position > position) {
        await client.undo();
        history = await client.history();
      }
      while (history.position < position) {
        await client.redo();
        history = await client.history();
      }
    });
  }

  async function runBatch(id: string) {
    const process = batchProcesses.find((p) => p.id === id);
    if (!client || !info.open || !process) return;
    await guard(async () => notify(await process.run(client), "info"));
  }

  async function search() {
    if (!client || !info.open) return;
    await guard(async () => {
      results = query.trim() ? await client.search(query.trim(), "", 100) : [];
      if (query.trim()) setLayout(showPanel(layout, "search"));
    });
  }

  async function essence(id: number, action: "extract" | "replace") {
    if (!client) return;
    await guard(async () => {
      if (action === "extract") {
        const target = await hostCommand<string | null>("saveDialog", { suggested: "essence.bin", data: true });
        if (target) notify(`Extracted ${(await client.extractEssence(id, target)).size.toLocaleString()} bytes`, "info");
      } else {
        const source = await hostCommand<string | null>("openDialog", { data: true });
        if (source) await client.replaceEssence(id, source);
      }
    });
  }

  /// Shortcuts the page handles itself: all of them in a browser and on Windows, none where the native menus do.
  function keydown(event: KeyboardEvent) {
    if (!(event.ctrlKey || event.metaKey) || nativeMenu?.nativeShortcuts) return;
    const inText = event.target instanceof HTMLInputElement || event.target instanceof HTMLTextAreaElement;
    if ((event.key === "z" || event.key === "Z" || event.key === "y") && inText) return;
    const item = event.key === "y" && !event.shiftKey ? menus.flatMap((m) => m.items).find((i) => i.id === "redo" && i.enabled) : itemForShortcut(menus, event);
    if (!item) return;
    event.preventDefault();
    menu(item.id);
  }

  onMount(() => {
    if (!client) return;
    const off = client.onEvent((method, params) => {
      if (method === "doc.changed") {
        const p = params as { changes: ChangeSet; info: DocInfo; mobsChanged?: boolean };
        info = p.info;
        void applyChanges(p.changes, p.mobsChanged ?? true);
      } else if (method === "doc.state") {
        info = params as DocInfo;
      } else if (method === "doc.opened") {
        info = params as DocInfo;
      }
    });
    window.__aafEvent = (event) => client.dispatch(event.method, event.params);
    window.__aafMenu = menu;
    void loadSetting("layout").then((saved) => {
      if (saved !== null) layout = parseLayout(saved);
      layoutLoaded = true;
    });
    window.__aafOpenFile = (path) => {
      dragging = false;
      void open(path);
    };
    void (async () => {
      const current = await client.docInfo();
      if (current.open) await reloadDocument(current);
      if (window.__aafSmoke) {
        const result = await runSmokeTest(client, window.__aafSmoke.file, (file) => hostCommand("simulateDrop", { path: file }), (id) => hostCommand<boolean>("simulateMenu", { id }));
        await hostCommand("quit", result);
      }
    })();
    return off;
  });
</script>

<svelte:window onfocusin={trackFocus} onfocusout={trackFocus} onkeydown={keydown} ondragenter={dragOver} ondragover={dragOver} ondrop={dropped} />

{#if dragging}
  <div class="drop-hint" aria-hidden="true"><span>Drop an AAF file to open it</span></div>
{/if}

<div class="app" class:busy aria-busy={busy}>
  <header class="toolbar">
    {#if !nativeMenu}
      <button onclick={() => open()} title="Open (Ctrl+O)">Open…</button>
      <button onclick={() => save()} disabled={!info.open} title="Save (Ctrl+S)">Save</button>
      <button onclick={() => save(true)} disabled={!info.open} title="Save as (Ctrl+Shift+S)">Save As…</button>
      <span class="sep"></span>
      <button onclick={undo} disabled={!info.canUndo} title={info.undo ? `Undo ${info.undo} (Ctrl+Z)` : "Undo"}>Undo</button>
      <button onclick={redo} disabled={!info.canRedo} title={info.redo ? `Redo ${info.redo} (Ctrl+Shift+Z)` : "Redo"}>Redo</button>
      <span class="sep"></span>
      <Menu label="View" items={viewMenu} onpick={menu} />
      <Menu label="Batch" items={batchProcesses} disabled={!info.open || busy} onpick={runBatch} />
    {/if}
    <form class="search" onsubmit={(e) => (e.preventDefault(), search())}>
      <input id="search" type="search" placeholder="Search names and IDs" bind:value={query} disabled={!info.open} />
    </form>
    <span class="file">
      {#if info.open}
        {info.name}{#if info.dirty}<span class="dirty" title="Unsaved changes">●</span>{/if}
        <span class="muted">· {info.objectCount?.toLocaleString()} objects · v{info.version}</span>
      {:else}
        <span class="muted">No file open</span>
      {/if}
      {#if busy}<span class="muted working">working…</span>{/if}
    </span>
    {#if busy}<div class="progress" role="progressbar" aria-label="Working"></div>{/if}
  </header>

  {#if !client}
    <main class="empty">
      <p>This page is the AAF Editor's user interface and needs to run inside the editor application.</p>
    </main>
  {:else if !info.open || !tree}
    <main class="empty">
      <p>Open an AAF file to start.</p>
      <button onclick={() => open()}>Open…</button>
    </main>
  {:else}
    <main class="workspace">
      <Dock {layout} onchange={setLayout} {badges}>
        {#snippet panel(id)}
          {#if id === "objects" && tree}
            <TreeView bind:this={treeView} {tree} version={treeVersion} {selected} onselect={(id) => select(id)} onchanged={() => treeVersion++} />
          {:else if id === "search"}
            <div class="results">
              {#if results.length > 0}
                <div class="results-head">
                  <span>{results.length} matches</span>
                  <button class="icon" title="Clear" onclick={() => (results = [])}>✕</button>
                </div>
                {#each results as hit (hit.id)}
                  <button class="result" class:selected={hit.id === selected} onclick={() => select(hit.id, true)}>
                    {hit.label} <span class="muted">{hit.class}</span>
                  </button>
                {/each}
              {:else}
                <p class="empty-panel">Search names and IDs with the box above.</p>
              {/if}
            </div>
          {:else if id === "properties"}
            {#if object}
              <PropertyPanel {client} {object} onselect={(id) => select(id, true)} onerror={(m) => notify(m)} onessence={essence} ontimeline={openTimeline} />
            {:else}
              <p class="empty-panel">Select an object.</p>
            {/if}
          {:else if id === "diagnostics"}
            <DiagnosticsPanel {diagnostics} onselect={(id) => select(id, true)} onvalidate={validate} />
          {:else if id === "history"}
            <HistoryPanel {history} ongoto={goto} />
          {/if}
        {/snippet}
        {#snippet centre()}
          {#if activeTimeline !== null}
            <div class="timelines">
              <nav class="tabs">
                {#each timelines as t (t)}
                  <span class="tab" class:active={t === activeTimeline}>
                    <button class="link" onclick={() => (activeTimeline = t)}>{mobName(t)}</button>
                    {#if t !== mainTimeline}
                      <button class="icon" title="Close" onclick={() => closeTimeline(t)}>✕</button>
                    {/if}
                  </span>
                {/each}
              </nav>
              <TimelineView {client} mob={activeTimeline} {selected} {mobs} onselect={(id) => select(id, true)} onerror={(m) => notify(m)} onwarning={(m) => notify(m, "info")} />
            </div>
          {:else}
            <p class="empty-panel">This file has no composition. Open a mob's timeline from its properties.</p>
          {/if}
        {/snippet}
      </Dock>
    </main>
  {/if}
  {#if message}
    <div class="message {message.kind}" role="alert">
      <span>{message.text}</span>
      <button class="icon" onclick={() => (message = null)}>✕</button>
    </div>
  {/if}
</div>

<style>
  :global(:root) {
    --bg: #ffffff;
    --panel: #f6f7f9;
    --text: #1d2126;
    --muted: #6b7280;
    --border: #d9dde3;
    --hover: #eef1f5;
    --selection: #dbe7ff;
    --accent: #2f6fe4;
    --danger: #c0362c;
    --warn: #9a6400;
    --warn-bg: #fff4dc;
    --ok: #1f7a3a;
    --mono: ui-monospace, "SF Mono", Menlo, Consolas, monospace;
    color-scheme: light;
  }
  @media (prefers-color-scheme: dark) {
    :global(:root) {
      --bg: #17191c;
      --panel: #1f2226;
      --text: #e3e6ea;
      --muted: #9098a3;
      --border: #33383f;
      --hover: #262a30;
      --selection: #22385f;
      --accent: #6d9dff;
      --danger: #ff7b6e;
      --warn: #f0b44c;
      --warn-bg: #3a2f1a;
      --ok: #62c883;
      color-scheme: dark;
    }
  }
  :global(html, body) {
    margin: 0;
    height: 100%;
    background: var(--bg);
    color: var(--text);
    font: 13px/1.4 system-ui, -apple-system, "Segoe UI", sans-serif;
  }
  :global(#app) {
    height: 100%;
  }
  :global(button) {
    font: inherit;
    color: var(--text);
    background: var(--panel);
    border: 1px solid var(--border);
    border-radius: 4px;
    padding: 3px 10px;
    cursor: pointer;
  }
  :global(button:disabled) {
    opacity: 0.45;
    cursor: default;
  }
  :global(button.small) {
    padding: 1px 8px;
    font-size: 12px;
  }
  :global(button.icon) {
    padding: 0 6px;
    border: none;
    background: none;
    color: var(--muted);
  }
  :global(button.danger) {
    color: var(--danger);
  }
  :global(button.link) {
    border: none;
    background: none;
    color: var(--accent);
    padding: 0;
    text-align: left;
  }
  :global(input, select) {
    font: inherit;
    color: var(--text);
    background: var(--bg);
    border: 1px solid var(--border);
    border-radius: 4px;
    padding: 2px 6px;
  }
  .app {
    position: relative;
    display: flex;
    flex-direction: column;
    height: 100%;
  }
  .app.busy {
    cursor: progress;
  }
  .toolbar {
    position: relative;
    display: flex;
    gap: 6px;
    align-items: center;
    padding: 6px 8px;
    border-bottom: 1px solid var(--border);
    background: var(--panel);
    flex-wrap: wrap;
  }
  .sep {
    width: 1px;
    height: 20px;
    background: var(--border);
  }
  .search {
    flex: 1;
    min-width: 160px;
    max-width: 720px;
  }
  .search input {
    width: 100%;
    box-sizing: border-box;
  }
  .file {
    margin-left: auto;
    white-space: nowrap;
  }
  .dirty {
    color: var(--accent);
    margin-left: 4px;
  }
  .muted {
    color: var(--muted);
  }
  /* An indeterminate bar along the toolbar's bottom edge while a request runs; it fades in after a moment so quick
     requests do not flicker. */
  .progress {
    position: absolute;
    left: 0;
    right: 0;
    bottom: -1px;
    z-index: 30;
    height: 2px;
    overflow: hidden;
    opacity: 0;
    animation: appear 0.2s ease-out 0.3s forwards;
    pointer-events: none;
  }
  .progress::before {
    content: "";
    position: absolute;
    top: 0;
    bottom: 0;
    left: 0;
    width: 30%;
    background: linear-gradient(90deg, transparent, var(--accent), transparent);
    animation: sweep 1.4s ease-in-out infinite;
    will-change: transform;
  }
  .working {
    opacity: 0;
    animation: appear 0.2s ease-out 0.3s forwards;
  }
  @keyframes appear {
    to {
      opacity: 1;
    }
  }
  @keyframes sweep {
    from {
      transform: translateX(-100%);
    }
    to {
      transform: translateX(333%);
    }
  }
  @media (prefers-reduced-motion: reduce) {
    .progress::before {
      width: 100%;
      animation: pulse 2s ease-in-out infinite;
    }
  }
  @keyframes pulse {
    50% {
      opacity: 0.3;
    }
  }
  .message {
    position: absolute;
    left: 12px;
    right: 12px;
    bottom: 12px;
    z-index: 20;
    display: flex;
    justify-content: space-between;
    align-items: flex-start;
    gap: 12px;
    max-height: 40%;
    overflow: auto;
    padding: 8px 10px;
    border-radius: 6px;
    font-size: 12px;
    box-shadow: 0 4px 16px rgb(0 0 0 / 0.25);
  }
  .message span {
    white-space: pre-line;
  }
  .message.error {
    background: var(--warn-bg);
    color: var(--danger);
  }
  .message.info {
    background: var(--selection);
  }
  .empty {
    padding: 32px;
    color: var(--muted);
  }
  .workspace {
    flex: 1;
    min-height: 0;
    display: flex;
  }
  .empty-panel {
    padding: 12px;
    margin: 0;
    color: var(--muted);
  }
  .results {
    overflow: auto;
    display: flex;
    flex-direction: column;
  }
  .results-head {
    display: flex;
    justify-content: space-between;
    padding: 4px 8px;
    color: var(--muted);
    font-size: 12px;
  }
  .result {
    border: none;
    background: none;
    text-align: left;
    padding: 2px 10px;
    border-radius: 0;
  }
  .result.selected {
    background: var(--selection);
  }
  .timelines {
    flex: 1;
    display: flex;
    flex-direction: column;
    min-height: 0;
  }
  .tabs {
    display: flex;
    gap: 2px;
    padding: 2px 6px 0;
    border-bottom: 1px solid var(--border);
    overflow-x: auto;
  }
  .tab {
    display: flex;
    align-items: center;
    gap: 2px;
    padding: 2px 4px 2px 8px;
    border-radius: 4px 4px 0 0;
    font-size: 12px;
    white-space: nowrap;
  }
  .tab.active {
    background: var(--panel);
    font-weight: 600;
  }
  .drop-hint {
    position: fixed;
    inset: 8px;
    border: 2px dashed var(--accent);
    border-radius: 10px;
    background: color-mix(in srgb, var(--bg) 70%, transparent);
    display: flex;
    align-items: center;
    justify-content: center;
    pointer-events: none;
    z-index: 100;
  }
  .drop-hint span {
    font-size: 18px;
    padding: 10px 18px;
    border-radius: 8px;
    background: var(--panel);
    color: var(--text);
  }
</style>
