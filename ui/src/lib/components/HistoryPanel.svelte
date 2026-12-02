<script lang="ts">
  interface Props {
    history: { items: string[]; position: number };
    ongoto: (position: number) => void;
  }

  let { history, ongoto }: Props = $props();
</script>

<ul class="history">
  <li class:current={history.position === 0}>
    <button class="link" onclick={() => ongoto(0)}>Opened file</button>
  </li>
  {#each history.items as item, i (i)}
    <li class:current={history.position === i + 1} class:undone={i >= history.position}>
      <button class="link" onclick={() => ongoto(i + 1)}>{item}</button>
    </li>
  {/each}
</ul>

<style>
  .history {
    list-style: none;
    margin: 0;
    padding: 4px 10px;
    overflow: auto;
    font-size: 12px;
  }
  li {
    padding: 2px 0;
  }
  .current {
    font-weight: 600;
  }
  .undone {
    opacity: 0.55;
  }
</style>
