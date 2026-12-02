<script lang="ts">
  import type { Diagnostic } from "../rpc";

  interface Props {
    diagnostics: Diagnostic[] | null;
    onselect: (id: number) => void;
    onvalidate: () => void;
  }

  let { diagnostics, onselect, onvalidate }: Props = $props();

  const counts = $derived({
    error: diagnostics?.filter((d) => d.severity === "error").length ?? 0,
    warning: diagnostics?.filter((d) => d.severity === "warning").length ?? 0,
    info: diagnostics?.filter((d) => d.severity === "info").length ?? 0,
  });
</script>

<section class="diagnostics">
  <header>
    <button class="small" onclick={onvalidate}>Validate</button>
    {#if diagnostics}<span class="muted">{counts.error} errors, {counts.warning} warnings, {counts.info} notes</span>{/if}
  </header>
  <div class="content">
    {#if diagnostics === null}
      <p class="muted">Run Validate to check the file.</p>
    {:else if diagnostics.length === 0}
      <p class="ok">No problems found.</p>
    {:else}
      <ul>
        {#each diagnostics as d, i (i)}
          <li class={d.severity}>
            <span class="severity">{d.severity}</span>
            {#if d.object !== null}
              <button class="link" onclick={() => onselect(d.object!)}>object {d.object}</button>
            {/if}
            <span>{d.message}</span>
          </li>
        {/each}
      </ul>
    {/if}
  </div>
</section>

<style>
  .diagnostics {
    display: flex;
    flex-direction: column;
    min-height: 0;
    font-size: 12px;
  }
  header {
    display: flex;
    gap: 10px;
    align-items: center;
    padding: 4px 10px;
  }
  .content {
    overflow: auto;
    flex: 1;
    padding: 0 10px 4px;
  }
  ul {
    list-style: none;
    margin: 0;
    padding: 0;
  }
  li {
    display: flex;
    gap: 8px;
    padding: 2px 0;
    align-items: baseline;
  }
  .severity {
    text-transform: uppercase;
    font-size: 10px;
    font-weight: 600;
    min-width: 56px;
  }
  .error .severity {
    color: var(--danger);
  }
  .warning .severity {
    color: var(--warn);
  }
  .info .severity {
    color: var(--muted);
  }
  .ok {
    color: var(--ok);
  }
  .muted {
    color: var(--muted);
  }
</style>
