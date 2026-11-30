import type { FadeConversionReport, FadeRemovalReport, RpcClient, SampleAccurateEditReport } from "./rpc";

export interface BatchProcess {
  id: string;
  label: string;
  description: string;
  /// Runs the process as one undoable step and returns a summary for the message bar.
  run: (client: RpcClient) => Promise<string>;
}

const plural = (n: number, one: string, many = `${one}s`) => `${n.toLocaleString()} ${n === 1 ? one : many}`;

export function sampleAccurateEditSummary(r: SampleAccurateEditReport): string {
  const total = r.cuts + r.silenced;
  const mobs = r.mobsDeleted > 0 ? plural(r.mobsDeleted, "unused mob") : "";
  if (total === 0) return mobs ? `Deleted ${mobs}.` : "No sample-accurate edits found.";
  const how = [r.cuts > 0 ? plural(r.cuts, "cut") : "", r.silenced > 0 ? `${r.silenced.toLocaleString()} silenced` : ""].filter(Boolean).join(", ");
  return `Removed ${plural(total, "sample-accurate edit")} (${how})${mobs ? `; deleted ${mobs}` : ""}.`;
}

const kMaxNotes = 5;

export function fadeConversionSummary(r: FadeConversionReport): string {
  const total = r.converted + r.shortened + r.cuts + r.kept;
  const mobs = r.mobsDeleted > 0 ? plural(r.mobsDeleted, "unused mob") : "";
  if (total === 0) return mobs ? `Deleted ${mobs}.` : "No rendered fades found.";
  const done = r.converted + r.shortened;
  const parts = [
    r.shortened > 0 ? `${r.shortened.toLocaleString()} shortened` : "",
    r.cuts > 0 ? `${plural(r.cuts, "cut")} instead` : "",
    r.kept > 0 ? `${r.kept.toLocaleString()} left rendered` : "",
  ].filter(Boolean);
  const head = `Converted ${done.toLocaleString()} of ${plural(total, "rendered fade")} to audio dissolves${parts.length ? ` (${parts.join(", ")})` : ""}${mobs ? `; deleted ${mobs}` : ""}.`;
  return withNotes(head, r.notes);
}

export function fadeRemovalSummary(r: FadeRemovalReport): string {
  const total = r.cuts + r.silenced;
  const mobs = r.mobsDeleted > 0 ? plural(r.mobsDeleted, "unused mob") : "";
  if (total === 0) return mobs ? `Deleted ${mobs}.` : "No rendered fades found.";
  const how = [r.cuts > 0 ? plural(r.cuts, "cut") : "", r.silenced > 0 ? `${r.silenced.toLocaleString()} with silence` : ""].filter(Boolean).join(", ");
  return withNotes(`Deleted ${plural(total, "rendered fade")} (${how})${mobs ? `; deleted ${mobs}` : ""}.`, r.notes);
}

function withNotes(head: string, notes: string[]): string {
  const shown = notes.slice(0, kMaxNotes);
  const more = notes.length - shown.length;
  return [head, ...shown, ...(more > 0 ? [`…and ${more.toLocaleString()} more.`] : [])].join("\n");
}

export const batchProcesses: BatchProcess[] = [
  {
    id: "removeSampleAccurateEdits",
    label: "Remove sample-accurate edits",
    description:
      "Removes every Pro Tools “Sample accurate edit” clip from every composition. Frames next to a clip become a cut using its media handle; the rest become silence. Then deletes the master clips and sources nothing uses any more.",
    run: async (client) => sampleAccurateEditSummary(await client.removeSampleAccurateEdits()),
  },
  {
    id: "convertRenderedFades",
    label: "Convert rendered fades to audio dissolves",
    description:
      "Replaces Pro Tools’ rendered fades and crossfades with real crossfades (Media Composer audio dissolves) that Pro Tools imports as fades, using the clips’ media handles. A fade is shortened where the handles are too short, a crossfade with no room becomes a cut, and a fade that cannot be covered stays rendered. Then deletes the fade clips nothing uses any more.",
    run: async (client) => fadeConversionSummary(await client.convertRenderedFades()),
  },
  {
    id: "removeRenderedFades",
    label: "Delete rendered fades",
    description:
      "Deletes the fades, crossfades and fade regions Pro Tools renders for Media Composer, leaving the unfaded audio. Clips are extended over a fade using their media handles (a crossfade half to each); what the handles cannot cover becomes silence, as do rendered regions made of fades. Real crossfades (transitions) are kept. Then deletes the fade clips nothing uses any more.",
    run: async (client) => fadeRemovalSummary(await client.removeRenderedFades()),
  },
];
