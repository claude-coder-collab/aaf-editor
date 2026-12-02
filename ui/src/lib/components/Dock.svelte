<script lang="ts">
  import type { Snippet } from "svelte";

  import { activePanel, areaLabels, areaShown, hidePanel, minimumSize, movePanel, panelLabels, resizeArea, showPanel, visiblePanels, type AreaId, type Layout, type PanelId } from "../layout";

  interface Props {
    layout: Layout;
    onchange: (layout: Layout) => void;
    /// Renders a panel's content.
    panel: Snippet<[PanelId]>;
    /// Renders the editor area in the middle.
    centre: Snippet;
    /// A short count shown on a panel's tab.
    badges?: Partial<Record<PanelId, string>>;
  }

  let { layout, onchange, panel, centre, badges = {} }: Props = $props();

  interface Target {
    area: AreaId;
    /// Position among the area's visible panels other than the dragged one.
    index: number;
    /// The tab the dragged one would go in front of, or null at the end.
    before: PanelId | null;
  }

  const DRAG_THRESHOLD = 5;
  const CENTRE_MIN = 200;

  let root: HTMLElement | undefined = $state();
  let middle: HTMLElement | undefined = $state();
  let pressed: { panel: PanelId; x: number; y: number } | null = null;
  let drag = $state<{ panel: PanelId; x: number; y: number; target: Target | null } | null>(null);
  let suppressClick = false;
  let resizing = $state<AreaId | null>(null);

  function targetAt(x: number, y: number, dragged: PanelId): Target | null {
    const element = document.elementsFromPoint(x, y).find((e) => e instanceof HTMLElement && e.dataset.dockArea !== undefined) as HTMLElement | undefined;
    const area = element?.dataset.dockArea as AreaId | undefined;
    if (!element || !area) return null;
    const others = visiblePanels(layout, area).filter((p) => p !== dragged);
    const bar = element.querySelector<HTMLElement>("[data-dock-tabs]");
    const barRect = bar?.getBoundingClientRect();
    if (!bar || !barRect || y < barRect.top || y > barRect.bottom) return { area, index: others.length, before: null };
    const tabs = [...bar.querySelectorAll<HTMLElement>("[data-dock-panel]")].filter((t) => t.dataset.dockPanel !== dragged);
    const index = tabs.filter((t) => {
      const r = t.getBoundingClientRect();
      return r.left + r.width / 2 < x;
    }).length;
    return { area, index, before: others[index] ?? null };
  }

  function tabDown(event: PointerEvent, id: PanelId) {
    if (event.button !== 0) return;
    pressed = { panel: id, x: event.clientX, y: event.clientY };
  }

  function pointerMove(event: PointerEvent) {
    if (resizing) {
      resize(resizing, event);
      return;
    }
    if (!pressed) return;
    if (!drag && Math.hypot(event.clientX - pressed.x, event.clientY - pressed.y) < DRAG_THRESHOLD) return;
    event.preventDefault();
    drag = { panel: pressed.panel, x: event.clientX, y: event.clientY, target: targetAt(event.clientX, event.clientY, pressed.panel) };
  }

  function pointerUp() {
    if (drag) {
      suppressClick = true;
      if (drag.target) onchange(movePanel(layout, drag.panel, drag.target.area, drag.target.index));
    }
    drag = null;
    pressed = null;
    resizing = null;
  }

  function keydown(event: KeyboardEvent) {
    if (event.key === "Escape" && drag) {
      drag = null;
      pressed = null;
      suppressClick = true;
      event.preventDefault();
    }
  }

  function tabClick(id: PanelId) {
    if (suppressClick) {
      suppressClick = false;
      return;
    }
    onchange(showPanel(layout, id));
  }

  function startResize(event: PointerEvent, area: AreaId) {
    if (event.button !== 0) return;
    event.preventDefault();
    resizing = area;
  }

  function resize(area: AreaId, event: PointerEvent) {
    if (!root || !middle) return;
    const outer = root.getBoundingClientRect();
    const inner = middle.getBoundingClientRect();
    const otherSide = (side: "left" | "right") => (areaShown(layout, side) ? layout.areas[side].size : 0);
    let size: number;
    let room: number;
    if (area === "left") {
      size = event.clientX - outer.left;
      room = outer.width - otherSide("right") - CENTRE_MIN;
    } else if (area === "right") {
      size = outer.right - event.clientX;
      room = outer.width - otherSide("left") - CENTRE_MIN;
    } else {
      size = inner.bottom - event.clientY;
      room = inner.height - CENTRE_MIN / 2;
    }
    onchange(resizeArea(layout, area, Math.min(size, room)));
  }

  const isTarget = (area: AreaId) => drag?.target?.area === area;
</script>

<svelte:window onpointermove={pointerMove} onpointerup={pointerUp} onpointercancel={pointerUp} onkeydown={keydown} />

{#snippet area(id: AreaId)}
  {@const visible = visiblePanels(layout, id)}
  {@const active = activePanel(layout, id)}
  <section class="area {id}" class:target={isTarget(id)} data-dock-area={id} aria-label={areaLabels[id]} style:flex-basis="{layout.areas[id].size}px" style:--minimum="{minimumSize[id]}px">
    <div class="tabs" role="tablist" data-dock-tabs>
      {#each visible as p (p)}
        <div class="tab" class:active={p === active} class:dragged={drag?.panel === p} class:insert={isTarget(id) && drag?.target?.before === p} data-dock-panel={p}>
          <button role="tab" aria-selected={p === active} onpointerdown={(e) => tabDown(e, p)} onclick={() => tabClick(p)}>{panelLabels[p]}{#if badges[p]}<span class="badge">{badges[p]}</span>{/if}</button>
          <button class="icon close" title="Hide {panelLabels[p]}" aria-label="Hide {panelLabels[p]}" onclick={() => onchange(hidePanel(layout, p))}>✕</button>
        </div>
      {/each}
      <span class="end" class:insert={isTarget(id) && drag?.target?.before === null}></span>
    </div>
    {#each visible as p (p)}
      <div class="body" class:inactive={p !== active} role="tabpanel" aria-label={panelLabels[p]}>{@render panel(p)}</div>
    {/each}
  </section>
{/snippet}

{#snippet splitter(id: AreaId)}
  <div class="splitter {id === 'bottom' ? 'horizontal' : 'vertical'}" class:active={resizing === id} role="separator" aria-label="Resize {areaLabels[id]}" onpointerdown={(e) => startResize(e, id)}></div>
{/snippet}

<div class="dock" class:dragging={drag !== null} class:resizing={resizing !== null} bind:this={root}>
  {#if areaShown(layout, "left")}
    {@render area("left")}
    {@render splitter("left")}
  {/if}
  <div class="middle" bind:this={middle}>
    <div class="centre">
      {@render centre()}
      {#if drag}
        {#each ["left", "right", "bottom"] as const as id (id)}
          {#if !areaShown(layout, id)}
            <div class="zone {id}" class:target={isTarget(id)} data-dock-area={id}><span>{areaLabels[id]}</span></div>
          {/if}
        {/each}
      {/if}
    </div>
    {#if areaShown(layout, "bottom")}
      {@render splitter("bottom")}
      {@render area("bottom")}
    {/if}
  </div>
  {#if areaShown(layout, "right")}
    {@render splitter("right")}
    {@render area("right")}
  {/if}
</div>

{#if drag}
  <div class="ghost" style:left="{drag.x + 12}px" style:top="{drag.y + 8}px" aria-hidden="true">{panelLabels[drag.panel]}</div>
{/if}

<style>
  .dock {
    flex: 1;
    min-height: 0;
    display: flex;
  }
  .dock.dragging,
  .dock.dragging * {
    cursor: grabbing;
    user-select: none;
  }
  .dock.resizing {
    user-select: none;
  }
  .middle {
    flex: 1 1 0;
    min-width: 200px;
    display: flex;
    flex-direction: column;
  }
  .centre {
    position: relative;
    flex: 1 1 0;
    min-height: 100px;
    min-width: 0;
    display: flex;
    flex-direction: column;
  }
  .area {
    flex-grow: 0;
    flex-shrink: 1;
    min-width: var(--minimum);
    min-height: 0;
    display: flex;
    flex-direction: column;
    background: var(--bg);
    outline: 2px solid transparent;
    outline-offset: -2px;
  }
  .area.bottom {
    min-width: 0;
    min-height: var(--minimum);
  }
  .area.target,
  .zone.target {
    outline-color: var(--accent);
    background: color-mix(in srgb, var(--accent) 8%, var(--bg));
  }
  .tabs {
    display: flex;
    align-items: stretch;
    gap: 2px;
    padding: 0 6px;
    border-bottom: 1px solid var(--border);
    background: var(--panel);
    overflow-x: auto;
    flex-shrink: 0;
  }
  .tab {
    position: relative;
    display: flex;
    align-items: center;
    border-bottom: 2px solid transparent;
  }
  .tab.active {
    border-bottom-color: var(--accent);
  }
  .tab.dragged {
    opacity: 0.4;
  }
  .tab button[role="tab"] {
    border: none;
    background: none;
    border-radius: 0;
    padding: 6px 4px 6px 10px;
    color: var(--muted);
    white-space: nowrap;
    touch-action: none;
  }
  .tab.active button[role="tab"] {
    color: var(--text);
  }
  .badge {
    margin-left: 6px;
    padding: 0 5px;
    border-radius: 8px;
    background: var(--hover);
    color: var(--muted);
    font-size: 11px;
  }
  .close {
    visibility: hidden;
    font-size: 10px;
  }
  .tab:hover .close,
  .tab.active .close,
  .close:focus-visible {
    visibility: visible;
  }
  .tab.insert::before,
  .end.insert::before {
    content: "";
    position: absolute;
    left: -2px;
    top: 4px;
    bottom: 4px;
    width: 2px;
    background: var(--accent);
  }
  .end {
    position: relative;
    flex: 1;
    min-width: 12px;
  }
  .end.insert::before {
    left: 0;
  }
  .body {
    flex: 1;
    min-height: 0;
    overflow: hidden;
    display: flex;
    flex-direction: column;
  }
  .body.inactive {
    display: none;
  }
  .body > :global(*) {
    flex: 1;
    min-height: 0;
  }
  .splitter {
    flex: 0 0 auto;
    background: var(--border);
    position: relative;
    z-index: 5;
  }
  .splitter.vertical {
    width: 1px;
    cursor: col-resize;
  }
  .splitter.horizontal {
    height: 1px;
    cursor: row-resize;
  }
  .splitter::after {
    content: "";
    position: absolute;
    inset: -3px 0;
  }
  .splitter.vertical::after {
    inset: 0 -3px;
  }
  .splitter:hover,
  .splitter.active {
    background: var(--accent);
  }
  .zone {
    position: absolute;
    z-index: 40;
    display: flex;
    align-items: center;
    justify-content: center;
    border: 2px dashed var(--border);
    border-radius: 6px;
    background: color-mix(in srgb, var(--bg) 85%, transparent);
    color: var(--muted);
    font-size: 12px;
  }
  .zone.left {
    left: 6px;
    top: 6px;
    bottom: 6px;
    width: 90px;
  }
  .zone.right {
    right: 6px;
    top: 6px;
    bottom: 6px;
    width: 90px;
  }
  .zone.bottom {
    left: 104px;
    right: 104px;
    bottom: 6px;
    height: 56px;
  }
  .ghost {
    position: fixed;
    z-index: 200;
    pointer-events: none;
    padding: 3px 10px;
    border-radius: 4px;
    background: var(--panel);
    border: 1px solid var(--accent);
    box-shadow: 0 4px 12px rgb(0 0 0 / 20%);
    font-size: 12px;
  }
</style>
