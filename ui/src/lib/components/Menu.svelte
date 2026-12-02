<script lang="ts">
  export interface MenuItem {
    id: string;
    label: string;
    description?: string;
    /// Shown with a check mark when true.
    checked?: boolean;
    enabled?: boolean;
  }

  let { label, items, disabled = false, onpick }: { label: string; items: MenuItem[]; disabled?: boolean; onpick: (id: string) => void } = $props();

  let open = $state(false);
  let root: HTMLElement | undefined = $state();

  function pick(id: string) {
    open = false;
    onpick(id);
  }

  function outside(event: MouseEvent) {
    if (open && root && !root.contains(event.target as Node)) open = false;
  }

  function keydown(event: KeyboardEvent) {
    if (open && event.key === "Escape") {
      open = false;
      event.preventDefault();
    }
  }
</script>

<svelte:window onmousedown={outside} onkeydown={keydown} />

<div class="menu" bind:this={root}>
  <button aria-haspopup="menu" aria-expanded={open} {disabled} onclick={() => (open = !open)}>{label} ▾</button>
  {#if open && !disabled}
    <div class="popup" role="menu">
      {#each items as item, i (`${i}:${item.id}`)}
        {#if item.id === ""}
          <hr />
        {:else if item.checked !== undefined}
          <button role="menuitemcheckbox" aria-checked={item.checked} title={item.description} disabled={item.enabled === false} onclick={() => pick(item.id)}><span class="check">{item.checked ? "✓" : ""}</span>{item.label}</button>
        {:else}
          <button role="menuitem" title={item.description} disabled={item.enabled === false} onclick={() => pick(item.id)}>{item.label}</button>
        {/if}
      {/each}
    </div>
  {/if}
</div>

<style>
  .menu {
    position: relative;
  }
  .popup {
    position: absolute;
    top: calc(100% + 2px);
    left: 0;
    z-index: 50;
    min-width: 220px;
    display: flex;
    flex-direction: column;
    padding: 4px 0;
    background: var(--bg);
    border: 1px solid var(--border);
    border-radius: 6px;
    box-shadow: 0 4px 16px rgb(0 0 0 / 18%);
  }
  .popup button {
    border: none;
    border-radius: 0;
    background: none;
    text-align: left;
    padding: 4px 12px;
    white-space: nowrap;
  }
  .check {
    display: inline-block;
    width: 1.2em;
  }
  hr {
    border: none;
    border-top: 1px solid var(--border);
    margin: 4px 0;
    width: 100%;
  }
  .popup button:hover,
  .popup button:focus-visible {
    background: var(--selection);
  }
</style>
