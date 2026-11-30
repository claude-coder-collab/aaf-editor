export interface RelinkReport {
  /// Media links that now point at a file in the folder.
  count: number;
  /// Media links (file URLs) looked at.
  locators: number;
  /// File names that are not in the folder.
  missing: string[];
  /// Files found in the folder.
  searched: number;
  /// True if the folder had too many files to list them all.
  truncated: boolean;
}

const kMaxNames = 5;

/// The message after relinking to `folder`.
export function relinkSummary(r: RelinkReport, folder: string): string {
  const name = folder.split(/[\\/]/).filter(Boolean).pop() ?? folder;
  const lines = [`Relinked ${r.count.toLocaleString()} of ${r.locators.toLocaleString()} media link${r.locators === 1 ? "" : "s"} to files in ${name}.`];
  if (r.missing.length > 0) {
    const shown = r.missing.slice(0, kMaxNames).join(", ");
    const more = r.missing.length - kMaxNames;
    lines.push(`Not found: ${shown}${more > 0 ? ` and ${more.toLocaleString()} more` : ""}.`);
  }
  if (r.truncated) lines.push(`Only the first ${r.searched.toLocaleString()} files in the folder were searched.`);
  return lines.join("\n");
}
